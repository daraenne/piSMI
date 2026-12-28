/* Matériel simulé pour le module noyau piSMI (hôte Linux x86_64).
 * Principe repris du banc espace utilisateur : les registres sont en PROT_NONE ; chaque accès
 * provoque SIGSEGV, on ouvre la page, on exécute UNE instruction (drapeau TF), puis SIGTRAP
 * applique l'effet matériel et referme la page.
 * Modèle fonctionnel tiré de doc/ : ni timings réels, ni aspects électriques. */
#define _GNU_SOURCE
#include "sim.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <signal.h>
#include <unistd.h>
#include <ucontext.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include <sanitizer/asan_interface.h>

#define PG 4096u
#define FIFO 64
#define SMI_D_BUS 0x7E60000Cu
#define RAM_PHYS 0x10000000u
#define RAM_TAILLE 0x100000u
#define ATTENTE_MAX 50000

/* ---------- journal ---------- */
static struct { char cle[32]; int n, erreur; } cles[64];
static int ncles, nechecs;
static char resume[4096];

void sim_vlog(const char *fmt, va_list ap) { vfprintf(stderr, fmt, ap); }
void sim_log(const char *fmt, ...) {
	va_list ap; va_start(ap, fmt); fputs("[sim] ", stderr); vfprintf(stderr, fmt, ap); fputc('\n', stderr); va_end(ap);
}
static void noter(const char *cle, int erreur, const char *fmt, va_list ap) {
	int i;
	for (i = 0; i < ncles && strcmp(cles[i].cle, cle); i++);
	if (i == ncles && ncles < 64) { snprintf(cles[i].cle, 32, "%s", cle); cles[i].erreur = erreur; ncles++; }
	if (cles[i].n++ < 5) {
		fprintf(stderr, "[sim][%s][%s] ", erreur ? "ERREUR" : "AVERT", cle); vfprintf(stderr, fmt, ap); fputc('\n', stderr);
	}
}
void sim_err(const char *cle, const char *fmt, ...) { va_list ap; va_start(ap, fmt); noter(cle, 1, fmt, ap); va_end(ap); }
void sim_avert(const char *cle, const char *fmt, ...) { va_list ap; va_start(ap, fmt); noter(cle, 0, fmt, ap); va_end(ap); }
int sim_nb(const char *cle) {
	int n = 0;
	for (int i = 0; i < ncles; i++) if (cle ? !strcmp(cles[i].cle, cle) : cles[i].erreur) n += cles[i].n;
	return n;
}
const char *__asan_default_options(void) {
	return "handle_segv=0:allow_user_segv_handler=1:detect_leaks=0:halt_on_error=0:allocator_may_return_null=1";
}
void __asan_on_error(void) { sim_err("asan", "accès mémoire hors limites (rapport ASan ci-dessous)"); }

/* ---------- registres ---------- */
enum { B_GPIO, B_SMI, B_CLK, B_DMA, NBLOCS };
static struct { const char *nom; uint32_t phys; uint32_t *hw; int fd; } blocs[NBLOCS] = {
	{ "GPIO", 0xFE200000u, 0, -1 }, { "SMI", 0xFE600000u, 0, -1 },
	{ "CLK", 0xFE101000u, 0, -1 }, { "DMA", 0xFE007000u, 0, -1 } };
static struct { uint8_t *app; int bloc, vivant; uint32_t debut; size_t taille; } zones[32];
static int nzones;
static uint8_t *user_app, *user_hw; static size_t user_fen;
static uint8_t *ram;
static struct { uint32_t off, taille; int vivant; } allocs[64];
static int nallocs; static uint32_t ram_suiv = 64;
static int canal_reserve = -1;

/* SMI */
static struct {
	uint32_t cs, L, restant, fait; int actif, done, seterr, aferr, moitie, panne;
	uint32_t tx[FIFO], rx[FIFO]; int ntx, nrx; uint32_t accu;
	uint32_t dcs; int d_done, d_attente;
} S;
static uint16_t perif = 0x1000;		/* le périphérique simulé rend 0x1000, 0x1001, ... */
sim_bus_t sim_bus[8192]; int sim_nbus;
/* DMA */
static struct { int actif, fin, erreur, bloque; uint32_t cb, ti, src, dst, len, next; void (*rappel)(void); } D[15];

#define R(b, off) blocs[b].hw[(off) / 4]
#define CS_ENABLE 1u
#define CS_WRITE (1u << 5)
#define CS_PXLDAT (1u << 14)
#define CS_RW 0x01005FE1u		/* bits mémorisés tels quels (hors W1C, impulsions et état) */

static int smi_valide(void) { return (S.cs | S.dcs) & 1; }
static int horloge(void) { return (R(B_CLK, 0xB0) >> 4) & 1; }
static void bus(int w, int direct, uint32_t a, uint16_t v) {
	sim_log("bus SMI %s%s dev=%u adr=0x%02x data=0x%04x", w ? "ECR" : "LECT", direct ? " direct" : "", (a >> 8) & 3, a & 63, v);
	if (sim_nbus < 8192) sim_bus[sim_nbus++] = (sim_bus_t){ w, direct, (a >> 8) & 3, a & 63, v };
}
/* doc SMI §6 : PXLDAT=1, WFORMAT=0, bus 16 bits => un mot de FIFO de 32 bits = deux transferts */
static int deux_par_mot(void) {
	uint32_t dev = (R(B_SMI, 8) >> 8) & 3, dsw = R(B_SMI, 0x14 + 8 * dev);
	uint32_t larg = ((S.cs & CS_WRITE) ? dsw : R(B_SMI, 0x10 + 8 * dev)) >> 30;
	return (S.cs & CS_PXLDAT) && larg == 1 && !((dsw >> 23) & 1);
}
static void push_tx(uint32_t v) {
	if (S.ntx == FIFO) { S.aferr = 1; sim_err("smi-fifo", "écriture dans la FIFO TX pleine, donnée perdue"); return; }
	S.tx[S.ntx++] = v;
}
static void tick_smi(void) {
	if (!smi_valide()) return;
	if ((S.actif || S.d_attente) && !horloge()) {
		if (!S.panne++) sim_err("smi-horloge", "transfert demandé alors que l'horloge SMI est arrêtée");
		return;
	}
	if (S.d_attente && !--S.d_attente) {
		if (S.dcs & 8) bus(1, 1, R(B_SMI, 0x38), R(B_SMI, 0x3C));
		else { R(B_SMI, 0x3C) = perif; bus(0, 1, R(B_SMI, 0x38), perif++); }
		S.d_done = 1;
	}
	if (!S.actif) return;
	int deux = deux_par_mot();
	if (S.restant) {
		if (S.cs & CS_WRITE) {
			if (!S.ntx) return;
			bus(1, 0, R(B_SMI, 8), S.moitie ? S.tx[0] >> 16 : S.tx[0]);
			if (deux && !S.moitie) S.moitie = 1;
			else { S.moitie = 0; memmove(S.tx, S.tx + 1, --S.ntx * 4); }
		} else {
			if (S.nrx == FIFO) return;
			uint16_t v = perif++; bus(0, 0, R(B_SMI, 8), v);
			if (deux && !S.moitie && S.restant > 1) { S.accu = v; S.moitie = 1; }
			else { S.rx[S.nrx++] = S.moitie ? S.accu | (uint32_t)v << 16 : v; S.moitie = 0; }
		}
		S.restant--; S.fait++;
	}
	if (!S.restant) { S.actif = 0; S.done = 1; S.moitie = 0; }
}
static uint8_t *ram_bus(uint32_t b, uint32_t n) {
	uint32_t o = (b & ~0xC0000000u) - RAM_PHYS;
	if ((b >> 30) != 3) return NULL;	/* le DMA du BCM2711 voit la RAM à 0xC0000000 */
	for (int i = 0; i < nallocs; i++)
		if (allocs[i].vivant && o >= allocs[i].off && o + n <= allocs[i].off + allocs[i].taille) return ram + o;
	return NULL;
}
static void charger_cb(int c) {
	uint32_t w[8]; uint8_t *p = ram_bus(D[c].cb, 32);
	if (!p || (D[c].cb & 31)) {
		sim_err("dma-cb", "DMA%d : 0x%08x n'est pas l'adresse bus d'un bloc de contrôle aligné sur 32 octets", c, D[c].cb);
		D[c].actif = 0; D[c].erreur = 1; return;
	}
	for (int i = 0; i < 32; i++) ((uint8_t *)w)[i] = p[i];
	D[c].ti = w[0]; D[c].src = w[1]; D[c].dst = w[2]; D[c].len = w[3]; D[c].next = w[5]; D[c].bloque = 0;
	sim_log("DMA%d CB=0x%08x TI=0x%08x SRC=0x%08x DST=0x%08x LEN=%u NEXT=0x%08x", c, D[c].cb, w[0], w[1], w[2], w[3], w[5]);
	if (((w[0] >> 6) & 1) && ((w[0] >> 16) & 31) != 4) sim_err("dma-permap", "DREQ %u au lieu de 4 (SMI)", (w[0] >> 16) & 31);
	if (w[2] == SMI_D_BUS && !((w[0] >> 6) & 1)) sim_err("dma-permap", "écriture SMI sans DEST_DREQ");
}
static void tick_dma(void) {
	for (int c = 0; c < 15; c++) {
		if (!D[c].actif) continue;
		if ((D[c].ti >> 6) & 1) {	/* cadencé par le DREQ TX du SMI */
			uint32_t dc = R(B_SMI, 0x30);
			if (!(((dc >> 28) & 1) && smi_valide() && (S.cs & CS_WRITE) && S.ntx < (int)(dc & 63))) continue;
		}
		if (D[c].len) {
			uint32_t n = D[c].len < 4 ? D[c].len : 4, v = 0; uint8_t *s = ram_bus(D[c].src, n), *d;
			if (!s) { sim_err("dma-src", "DMA%d : source 0x%08x hors de la mémoire allouée", c, D[c].src); D[c].actif = 0; D[c].erreur = 1; continue; }
			for (uint32_t i = 0; i < n; i++) v |= (uint32_t)s[i] << (8 * i);
			if (D[c].dst == SMI_D_BUS) push_tx(v);
			else if ((d = ram_bus(D[c].dst, n))) for (uint32_t i = 0; i < n; i++) d[i] = v >> (8 * i);
			else { sim_err("dma-dst", "DMA%d : destination 0x%08x invalide", c, D[c].dst); D[c].actif = 0; D[c].erreur = 1; continue; }
			if ((D[c].ti >> 8) & 1) D[c].src += n;
			if ((D[c].ti >> 4) & 1) D[c].dst += n;
			D[c].len -= n;
		}
		if (!D[c].len) {
			D[c].fin = 1; D[c].cb = D[c].next;
			if (D[c].next) charger_cb(c); else { D[c].actif = 0; if (D[c].rappel) D[c].rappel(); }
		}
	}
}
/* transfert lancé par le faux dmaengine : DREQ 4 (SMI), source incrémentée */
void sim_dma_lancer(int c, uint32_t src, uint32_t dst, uint32_t n, void (*fin)(void)) {
	memset(&D[c], 0, sizeof D[c]);
	D[c].ti = 4u << 16 | 1u << 8 | 1u << 6; D[c].src = src; D[c].dst = dst; D[c].len = n; D[c].rappel = fin; D[c].actif = 1;
	sim_log("DMA%d SRC=0x%08x DST=0x%08x LEN=%u", c, src, dst, n);
}
void sim_dma_arreter(int c) { memset(&D[c], 0, sizeof D[c]); }
void sim_tick(int n) { while (n-- > 0) { tick_dma(); tick_smi(); } }
int sim_smi_actif(void) { return S.actif; }
int sim_dma_actif(void) { for (int c = 0; c < 15; c++) if (D[c].actif) return 1; return 0; }
void sim_canal_reserve(int c) { canal_reserve = c; }

/* valeurs présentées à la lecture */
static void rafraichir(int b) {
	if (b == B_SMI) {
		int w = !!(S.cs & CS_WRITE);
		uint32_t v = S.cs & CS_RW;
		v |= S.done << 1 | S.actif << 2 | S.seterr << 13 | (uint32_t)S.aferr << 25;
		if (w && S.ntx < FIFO / 4) v |= 1u << 26;
		if (!w && S.nrx >= FIFO * 3 / 4) v |= 1u << 27;
		if (w && S.ntx < FIFO) v |= 1u << 28;
		if (!w && S.nrx) v |= 1u << 29;
		if (!S.ntx) v |= 1u << 30;
		if (S.nrx == FIFO) v |= 1u << 31;
		R(b, 0) = v; R(b, 4) = S.actif ? S.fait : S.L; R(b, 0xC) = S.nrx ? S.rx[0] : 0;
		R(b, 0x34) = (S.dcs & 9) | S.d_done << 2;
	} else if (b == B_DMA) for (int c = 0; c < 15; c++) {
		uint32_t *r = &R(b, c * 0x100);
		r[0] = (r[0] & 0x30FF0020u) | D[c].actif | D[c].fin << 1 | D[c].erreur << 8;
		r[1] = D[c].cb; r[2] = D[c].ti; r[3] = D[c].src; r[4] = D[c].dst; r[5] = D[c].len; r[7] = D[c].next;
	}
}
static void ecrit_smi(uint32_t off, uint32_t v) {
	int avant = smi_valide();
	if (off == 0) {
		if (v & 2) S.done = 0;
		if (v & (1u << 13)) S.seterr = 0;
		if (v & (1u << 25)) S.aferr = 0;
		if (avant && ((S.cs ^ v) & (CS_WRITE | CS_PXLDAT | 0xC0)))
			sim_avert("smi-ordre", "WRITE/PAD/PXLDAT modifié alors que le SMI est déjà validé (doc §4.2)");
		S.cs = v & CS_RW;
		if (v & 16) S.ntx = S.nrx = S.moitie = 0;
		if (!smi_valide()) S.actif = 0;
		if (v & 8) {
			if (!smi_valide()) sim_err("smi-start", "START sans ENABLE");
			else if (S.actif) sim_err("smi-start", "START ignoré : le transfert précédent n'est pas terminé (reste %u)", S.restant);
			else { S.actif = 1; S.done = 0; S.restant = S.L; S.fait = 0; S.moitie = 0; }
		}
	} else if (off == 0xC) push_tx(v);
	else if (off == 0x34) {
		if (v & 4) S.d_done = 0;
		S.dcs = v & 9;
		if (v & 2) { if (smi_valide()) S.d_attente = 3; else sim_err("smi-start", "START direct sans ENABLE"); }
	} else if (off <= 0x2C) {
		if (off == 4) S.L = v;
		if (avant) { S.seterr = 1; sim_avert("smi-ordre", "registre +0x%02x écrit alors que le SMI est validé : SETERR (doc §4.2)", off); }
	}
}
static void ecrit_dma(uint32_t off, uint32_t v) {
	uint32_t c = off >> 8, o = off & 0xFF;
	if (c >= 15) return;
	if (o == 4) { if (D[c].actif) sim_err("dma-actif", "DMA%u : CONBLK_AD écrit pendant un transfert", c); D[c].cb = v; return; }
	if (o) return;
	if (v & (1u << 31)) {
		if (D[c].actif) sim_err("dma-actif", "DMA%u : RESET pendant un transfert (reste %u octets)", c, D[c].len);
		memset(&D[c], 0, sizeof D[c]); return;
	}
	if (v & 2) D[c].fin = 0;
	if (!(v & 1)) { D[c].actif = 0; return; }
	if (D[c].actif) return;
	if ((int)c != canal_reserve)
		sim_err("dma-canal", "canal %u démarré à la main, mais dmaengine a attribué le canal %d", c, canal_reserve);
	if (!((R(B_DMA, 0xFF0) >> c) & 1)) { sim_err("dma-enable", "canal %u non validé dans ENABLE", c); return; }
	D[c].actif = 1; charger_cb(c);
}
static void ecrit(int b, uint32_t off, uint32_t avant, uint32_t v) {
	if (b == B_SMI) ecrit_smi(off, v);
	else if (b == B_DMA) ecrit_dma(off, v);
	else if (b == B_CLK) {
		if (v >> 24 != 0x5A) { sim_err("clk-passwd", "CLK +0x%x écrit sans le mot de passe 0x5A", off); R(b, off) = avant; }
		else R(b, off) = v & 0xFFFFFF;
	}
}

/* ---------- interception ---------- */
static struct { int type, zone; uint32_t off, avant; int ecriture; void *page; } acc;
static int attente;

static void quitter(int code) {
	fflush(stderr);
	printf("        arrêt : %s (voir le journal)\n", code == 3 ? "accès mémoire invalide (oops)" : "boucle d'attente sans fin");
	fflush(stdout); _exit(code);
}
static void on_segv(int s, siginfo_t *si, void *uc_) {
	ucontext_t *uc = uc_; uint8_t *a = si->si_addr; (void)s;
	acc.ecriture = (uc->uc_mcontext.gregs[REG_ERR] >> 1) & 1;
	acc.page = (void *)((uintptr_t)a & ~(uintptr_t)(PG - 1));
	if (a >= user_app && a < user_app + SIM_USER_TAILLE) {
		sim_err("user-direct", "mémoire utilisateur %s sans copy_%s_user", acc.ecriture ? "écrite" : "lue", acc.ecriture ? "to" : "from");
		acc.type = 1; mprotect(acc.page, PG, PROT_READ | PROT_WRITE); uc->uc_mcontext.gregs[REG_EFL] |= 0x100; return;
	}
	int z;
	for (z = nzones - 1; z >= 0 && !(a >= zones[z].app && a < zones[z].app + PG); z--);
	if (z < 0 || !zones[z].vivant) {
		sim_err("oops", "accès à l'adresse invalide %p%s", (void *)a, z >= 0 ? " (registres après iounmap)" : ""); quitter(3);
	}
	uint32_t off = (uint32_t)(a - zones[z].app) & ~3u; int b = zones[z].bloc;
	if (off < zones[z].debut || off >= zones[z].debut + zones[z].taille)
		sim_err("ioremap-taille", "%s +0x%x hors de la zone demandée à ioremap (%zu octets)", blocs[b].nom, off, zones[z].taille);
	sim_tick(1); rafraichir(b);
	acc.type = 0; acc.zone = z; acc.off = off; acc.avant = R(b, off);
	if (++attente > ATTENTE_MAX) { sim_err("blocage", "%d lectures de registres sans progrès (%s +0x%x)", attente, blocs[b].nom, off); quitter(4); }
	mprotect(acc.page, PG, PROT_READ | PROT_WRITE);
	uc->uc_mcontext.gregs[REG_EFL] |= 0x100;
}
static void on_trap(int s, siginfo_t *si, void *uc_) {
	ucontext_t *uc = uc_; (void)s; (void)si;
	mprotect(acc.page, PG, PROT_NONE);
	uc->uc_mcontext.gregs[REG_EFL] &= ~0x100LL;
	if (acc.type) return;
	int b = zones[acc.zone].bloc;
	if (acc.ecriture) { attente = 0; ecrit(b, acc.off, acc.avant, R(b, acc.off)); }
	else if (b == B_SMI && acc.off == 0xC) {
		if (S.nrx) { attente = 0; memmove(S.rx, S.rx + 1, --S.nrx * 4); }
		else { S.aferr = 1; sim_err("smi-fifo", "lecture de la FIFO RX vide"); }
	}
}
static void *partage(const char *nom, size_t n, int *fd) {
	*fd = memfd_create(nom, 0);
	if (*fd < 0 || ftruncate(*fd, n)) { perror("memfd"); exit(2); }
	return mmap(0, n, PROT_READ | PROT_WRITE, MAP_SHARED, *fd, 0);
}
static void demarrer(void) {
	int fd;
	for (int i = 0; i < NBLOCS; i++) blocs[i].hw = partage(blocs[i].nom, PG, &blocs[i].fd);
	user_hw = partage("user", SIM_USER_TAILLE, &fd);
	user_app = mmap(0, SIM_USER_TAILLE, PROT_NONE, MAP_SHARED, fd, 0);
	ram = mmap(0, RAM_TAILLE, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
	__asan_poison_memory_region(ram, RAM_TAILLE);
	/* valeurs de reset (doc §7) */
	R(B_SMI, 0x30) = 0x30u << 18 | 0x10u << 12 | 0x20u << 6 | 0x20u;
	for (int i = 0; i < 8; i++) R(B_SMI, 0x10 + 4 * i) = 0x0101000Cu;
	R(B_DMA, 0xFF0) = 0x7FFF;
	struct sigaction sa = { .sa_flags = SA_SIGINFO };
	sa.sa_sigaction = on_segv; sigaction(SIGSEGV, &sa, 0);
	sa.sa_sigaction = on_trap; sigaction(SIGTRAP, &sa, 0);
}

/* ---------- services pour noyau.c ---------- */
void *sim_ioremap(uint64_t phys, size_t taille) {
	for (int b = 0; b < NBLOCS; b++) if ((phys & ~(uint64_t)(PG - 1)) == blocs[b].phys && nzones < 32) {
		zones[nzones].app = mmap(0, PG, PROT_NONE, MAP_SHARED, blocs[b].fd, 0);
		zones[nzones].bloc = b; zones[nzones].vivant = 1; zones[nzones].debut = phys & (PG - 1); zones[nzones].taille = taille;
		nzones++;
		return zones[nzones - 1].app + zones[nzones - 1].debut;
	}
	sim_err("ioremap-adresse", "ioremap(0x%llx) : périphérique inconnu", (unsigned long long)phys);
	return NULL;
}
int sim_iounmap(const volatile void *p) {
	for (int z = 0; z < nzones; z++)
		if (zones[z].vivant && zones[z].app + zones[z].debut == p) { zones[z].vivant = 0; return 1; }
	return 0;
}
void *sim_ram_alloc(size_t n, uint64_t *bus_) {
	uint32_t t = (n + 63) & ~63u;
	if (nallocs == 64 || ram_suiv + t + 64 > RAM_TAILLE) return NULL;
	allocs[nallocs].off = ram_suiv; allocs[nallocs].taille = n; allocs[nallocs++].vivant = 1;
	uint8_t *p = ram + ram_suiv; *bus_ = 0xC0000000u | (RAM_PHYS + ram_suiv);
	ram_suiv += t + 64; __asan_unpoison_memory_region(p, n); return p;
}
int sim_ram_free(void *p, size_t n, uint64_t bus_) {
	uint32_t off = (uint8_t *)p - ram;
	for (int i = 0; i < nallocs; i++) if (allocs[i].vivant && allocs[i].off == off) {
		if (allocs[i].taille != n || bus_ != (0xC0000000u | (RAM_PHYS + off))) sim_err("dma-free", "taille ou adresse bus différente de l'allocation");
		for (int c = 0; c < 15; c++) if (D[c].actif) {
			uint32_t o = (D[c].src & ~0xC0000000u) - RAM_PHYS;
			if (o >= off && o < off + n) sim_err("dma-free-actif", "tampon libéré pendant que DMA%d le lit", c);
		}
		allocs[i].vivant = 0; __asan_poison_memory_region(p, n); return 1;
	}
	return 0;
}
uint32_t sim_reg(uint32_t phys) {
	for (int b = 0; b < NBLOCS; b++) if ((phys & ~(PG - 1)) == blocs[b].phys) { rafraichir(b); return R(b, phys & (PG - 1)); }
	return 0;
}
char *sim_user(size_t fenetre) { user_fen = fenetre; return (char *)user_app; }
uint8_t *sim_user_vue(void) { return user_hw; }
size_t sim_user_verif(const void *p, size_t n) {
	const uint8_t *q = p; size_t max = user_fen < SIM_USER_TAILLE ? user_fen : SIM_USER_TAILLE;
	if (q < user_app || q > user_app + max) return 0;
	size_t reste = max - (q - user_app); return n < reste ? n : reste;
}
static char ech_nom[32]; static int ech_n;
void sim_echec(const char *f, int n) { snprintf(ech_nom, 32, "%s", f); ech_n = n; }
int sim_doit_echouer(const char *f) { return ech_n > 0 && !strcmp(f, ech_nom) && --ech_n == 0; }

/* ---------- lanceur ---------- */
void sim_check(int ok, const char *fmt, ...) {
	if (ok) return;
	va_list ap; va_start(ap, fmt); size_t l = strlen(resume);
	l += snprintf(resume + l, sizeof resume - l, "        - "); vsnprintf(resume + l, sizeof resume - l, fmt, ap);
	l = strlen(resume); snprintf(resume + l, sizeof resume - l, "\n"); nechecs++; va_end(ap);
}
int sim_lancer(const char *nom, void (*f)(void)) {
	int st; fflush(stdout); fflush(stderr);
	pid_t p = fork();
	if (!p) {
		fprintf(stderr, "\n===== %s =====\n", nom);
		demarrer(); alarm(60); f();
		fputs(resume, stdout); fflush(stdout); fflush(stderr); _exit(nechecs ? 1 : 0);
	}
	waitpid(p, &st, 0);
	if (WIFSIGNALED(st)) printf("        arrêt : signal %d\n", WTERMSIG(st));
	int ok = WIFEXITED(st) && !WEXITSTATUS(st);
	printf("%s %s\n", ok ? "OK    " : "ECHEC ", nom); fflush(stdout);
	return !ok;
}
