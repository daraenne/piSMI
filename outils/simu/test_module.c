/* Tests du module KpiSMI sur le matériel simulé. Un test = un processus. */
#include <sim_noyau.h>
#include "sim.h"
#include "../../inc/smi.h"
#include "../../inc/dma.h"
int printf(const char *, ...); int snprintf(char *, size_t, const char *, ...);

#define SANS(cle) sim_check(!sim_nb(cle), "%s : %d anomalie(s)", cle, sim_nb(cle))
#define REG_CLK_CTL 0xFE1010B0u
#define REG_CLK_DIV 0xFE1010B4u

static struct file fichier; static struct inode noeud;

static void init(void) {
	int r = sim_module_init(); sim_check(r == 0, "Dinit retourne %d", r);
	if (sim_fops()) sim_fops()->open(&noeud, &fichier);
}
static ssize_t ecrire(const uint8_t *d, size_t n, size_t count) {
	char *u = sim_user(count); loff_t pos = 0;
	memcpy(sim_user_vue(), d, n); return sim_fops()->write(&fichier, u, count, &pos);
}
/* laisse le matériel terminer */
static void finir(void) { for (int i = 0; i < 20000 && (sim_dma_actif() || sim_smi_actif()); i++) sim_tick(1); }
static void bus_attendu(int debut, const uint8_t *d, int n, const char *quoi) {
	int bon = 0;
	for (int i = 0; i < n && debut + i < sim_nbus; i++) {
		sim_bus_t *b = &sim_bus[debut + i];
		if (!b->ecriture || b->direct || b->adr != 2 || b->data != d[i]) break;
		bon++;
	}
	sim_check(bon == n, "%s : %d mots corrects sur %d (bus : %d transferts)", quoi, bon, n, sim_nbus);
}

/* --- chargement / déchargement --- */
static void t_init(void) {
	init();
	for (int g = 2; g < 26; g++) {
		uint32_t f = (sim_reg(0xFE200000u + 4 * (g / 10)) >> (3 * (g % 10))) & 7;
		sim_check(f == 5, "GPIO%d : fonction %u au lieu de ALT1", g, f);
	}
	sim_check(sim_reg(REG_CLK_CTL) == (1u << 4 | 6) && sim_reg(REG_CLK_DIV) == 2u << 12, "horloge SMI mal réglée");
}
static void t_clk(void) { init(); SANS("ioremap-taille"); }
static void t_dma_malloc(void) { init(); SANS("asan"); }
static void t_dma_free(void) { init(); sim_module_exit(); SANS("dmam"); SANS("dma-free"); }
static void t_liberation(void) {
	init(); sim_module_exit(); SANS("iounmap"); SANS("chrdev");
	int n = sim_ressources(); sim_check(!n, "%d ressource(s) non rendue(s) après Dexit", n);
}

static const char *inj; static int inj_n;
static void t_un_echec(void) {
	sim_echec(inj, inj_n); int r = sim_module_init();
	sim_check(r < 0, "Dinit retourne %d malgré l'échec", r);
	SANS("oops"); SANS("classe"); SANS("cdev"); SANS("iounmap"); SANS("dma-free"); SANS("dma-canal"); SANS("chrdev");
	int n = sim_ressources(); sim_check(!n, "%d ressource(s) non rendue(s)", n);
}
static int echecs_init(void) {
	static const struct { const char *f; int max; } l[] = { { "alloc_chrdev_region", 1 }, { "class_create", 1 }, { "device_create", 1 },
		{ "cdev_add", 1 }, { "ioremap", 3 }, { "of_find_compatible_node", 1 },
		{ "of_dma_request_slave_channel", 1 }, { "dmaengine_slave_config", 1 }, { "kmalloc", 2 }, { "dma_alloc_coherent", 2 } };
	int k = 0;
	for (size_t i = 0; i < ARRAY_SIZE(l); i++) for (inj_n = 1; inj_n <= l[i].max; inj_n++) {
		char nom[80]; inj = l[i].f; snprintf(nom, sizeof nom, "Dinit : échec de %s n°%d", inj, inj_n); k += sim_lancer(nom, t_un_echec);
	}
	return k;
}

/* --- Dwrite --- */
static void t_ecriture(void) {
	uint8_t d[8] = { 1, 2, 3, 0x80, 0xFF, 6, 7, 8 };
	init(); ssize_t r = ecrire(d, 8, 8); finir();
	sim_check(r == 8, "retourne %zd", r); bus_attendu(0, d, 8, "données");
	sim_check(sim_nbus == 8, "%d transferts sur le bus au lieu de 8", sim_nbus);
	sim_check(!sim_smi_actif(), "le SMI attend encore des données : longueur SMI_L trop grande"); SANS("smi-fifo");
}
static void t_ecriture_impaire(void) {
	uint8_t d[5] = { 9, 8, 7, 6, 5 };
	init(); ssize_t r = ecrire(d, 5, 5); finir(); sim_check(r == 5, "retourne %zd", r); bus_attendu(0, d, 5, "données");
	sim_check(sim_nbus == 5 && !sim_smi_actif(), "%d transferts, SMI %s", sim_nbus, sim_smi_actif() ? "bloqué" : "au repos");
	SANS("dma-longueur"); r = ecrire(d, 4, 4); finir(); bus_attendu(5, d, 4, "écriture suivante");
}
static void t_ecriture_double(void) {
	uint8_t a[200], b[200];
	for (int i = 0; i < 200; i++) { a[i] = i; b[i] = 255 - i; }
	init(); ecrire(a, 200, 200); ecrire(b, 200, 200); finir();
	SANS("dma-actif"); SANS("smi-start"); bus_attendu(0, a, 200, "première écriture"); bus_attendu(200, b, 200, "seconde écriture");
}
static void t_ecriture_user(void) { uint8_t d[4] = { 1, 2, 3, 4 }; init(); ecrire(d, 4, 4); SANS("user-direct"); SANS("user-debord"); }
static void t_ecriture_enorme(void) {
	static uint8_t d[4096]; init(); ssize_t r = ecrire(d, sizeof d, 1u << 30); finir();
	SANS("kmalloc-taille"); sim_check(r > 0 && r <= 4096, "retourne %zd", r);
}
static void t_ecriture_kmalloc(void) {
	uint8_t d[4] = { 0 }; init(); sim_echec("kmalloc", 1); ssize_t r = ecrire(d, 4, 4);
	sim_check(r == -ENOMEM, "retourne %zd au lieu de -ENOMEM", r);
}
static void t_ecriture_vide(void) { uint8_t d[1] = { 0 }; init(); ssize_t r = ecrire(d, 0, 0); finir(); sim_check(r == 0 && !sim_nbus, "retourne %zd, %d transferts", r, sim_nbus); }
static void t_ecriture_mauvaise(void) {
	init(); loff_t pos = 0; char *u = sim_user(0); ssize_t r = sim_fops()->write(&fichier, u, 4, &pos);
	sim_check(r == -EFAULT, "adresse invalide : retourne %zd au lieu de -EFAULT", r);
}

/* --- Dread --- */
static void t_lecture_courte(void) {
	init(); loff_t pos = 0; char *u = sim_user(5); ssize_t r = sim_fops()->read(&fichier, u, 5, &pos);
	SANS("user-debord"); sim_check(r == 5 && !memcmp(sim_user_vue(), "test ", 5), "retourne %zd", r);
}
static void t_lecture_longue(void) {
	init(); loff_t pos = 0; char *u = sim_user(100); ssize_t r = sim_fops()->read(&fichier, u, 100, &pos);
	sim_check(r == 14, "retourne %zd pour un message de 14 octets", r);
	u = sim_user(100); r = sim_fops()->read(&fichier, u, 100, &pos); sim_check(r == 0, "2e lecture : %zd au lieu de 0 (fin de fichier)", r);
}

/* --- DMA --- */
static void horloge(int marche) { *(volatile uint32_t *)ioremap(REG_CLK_CTL, 4) = 0x5Au << 24 | (marche ? 1u << 4 | 6 : 0); }
static void t_dma_delai(void) {
	uint8_t d[200]; for (int i = 0; i < 200; i++) d[i] = i;
	init(); horloge(0); ecrire(d, 200, 200);
	ssize_t r = ecrire(d, 200, 200); sim_check(r == -EIO, "SMI bloqué : retourne %zd au lieu de -EIO", r);
	horloge(1); int avant = sim_nbus; r = ecrire(d, 200, 200); finir();
	sim_check(r == 200, "après le blocage : retourne %zd", r); bus_attendu(avant, d, 200, "après le blocage");
}
static void t_dma_prep(void) {
	uint8_t d[4] = { 0 }; init(); sim_echec("dmaengine_prep_slave_single", 1); ssize_t r = ecrire(d, 4, 4);
	sim_check(r == -EIO, "retourne %zd au lieu de -EIO", r);
}
static void t_dma_canal(void) { uint8_t d[4] = { 1, 2, 3, 4 }; init(); ecrire(d, 4, 4); SANS("dma-canal"); }

/* --- fonctions SMI sans DMA --- */
static void t_direct_ecr(void) {
	init(); int r = smi_direct_write(0, 0xBEEF, 0x2A, 1000); sim_check(r == 1, "retourne %d (délai dépassé)", r);
	sim_check(sim_nbus == 1 && sim_bus[0].direct && sim_bus[0].adr == 0x2A && sim_bus[0].data == 0xBEEF, "bus : data=0x%04x", sim_bus[0].data);
	sim_check(!(sim_reg(0xFE600034u) & 4), "DONE direct non effacé");
}
static void t_direct_lect(void) {
	uint32_t v = 0; init(); int r = smi_direct_read(0, &v, 0x2A, 1000);
	sim_check(r == 1 && v == 0x1000, "retourne %d, valeur 0x%x au lieu de 0x1000", r, v);
}
static void bloc_ecr(int n) {
	uint16_t d[300]; for (int i = 0; i < n; i++) d[i] = 0x100 + i;
	int r = smi_block_write(0, n, d, 2, 5000); int bon = 0;
	while (bon < n && bon < sim_nbus && sim_bus[bon].data == d[bon]) bon++;
	sim_check(r == 1 && bon == n && sim_nbus == n, "retourne %d, %d mots corrects sur %d, %d transferts", r, bon, n, sim_nbus);
	SANS("smi-fifo");
}
static void t_bloc_ecr(void) { init(); bloc_ecr(300); }
static void t_bloc_ecr_impair(void) { init(); bloc_ecr(7); }
static void bloc_lect(int n) {
	uint16_t d[100] = { 0 }; int r = smi_block_read(0, n, d, 2, 5000); int bon = 0;
	while (bon < n && d[bon] == 0x1000 + bon) bon++;
	sim_check(r == 1 && bon == n, "%d mots : retourne %d, %d corrects", n, r, bon);
}
static void t_bloc_lect(void) { init(); bloc_lect(100); }
static void t_bloc_lect_impair(void) { init(); bloc_lect(7); }
static void t_bloc_lect_apres_ecr(void) { uint8_t d[4] = { 1, 2, 3, 4 }; init(); ecrire(d, 4, 4); finir(); bloc_lect(8); }
static void t_bloc_lect_delai(void) {
	uint16_t d[4]; init(); *(volatile uint32_t *)(ioremap(REG_CLK_CTL, 4)) = 0x5Au << 24;	/* horloge coupée : rien n'arrive */
	int r = smi_block_read(0, 4, d, 2, 1000); sim_check(r == 0, "retourne %d au lieu de signaler le délai", r);
}

/* --- tout, sans aucune anomalie --- */
static void t_cycle(void) {
	uint8_t d[64]; for (int i = 0; i < 64; i++) d[i] = i * 3;
	init(); ecrire(d, 64, 64); finir(); loff_t pos = 0; sim_fops()->read(&fichier, sim_user(14), 14, &pos);
	sim_fops()->release(&noeud, &fichier); sim_module_exit();
	sim_check(!sim_nb(NULL), "%d erreur(s) relevée(s) par le banc", sim_nb(NULL));
	sim_check(!sim_nb("smi-ordre"), "%d avertissement(s) : registres SMI modifiés SMI validé", sim_nb("smi-ordre"));
	sim_check(!sim_ressources(), "ressources non rendues");
}
static void t_dexit_actif(void) {
	uint8_t d[200] = { 0 }; init(); ecrire(d, 200, 200); sim_module_exit(); SANS("dma-free-actif"); bus_attendu(0, d, 200, "fin du transfert");
	sim_check(!(sim_reg(0xFE600000u) & 1), "le SMI reste validé");
}

int main(void) {
	static const struct { const char *nom; void (*f)(void); } t[] = {
		{ "Dinit : GPIO et horloge", t_init }, { "CLK : taille ioremap", t_clk }, { "dma_malloc : taille allouée", t_dma_malloc },
		{ "dma_free : fonction de libération", t_dma_free }, { "Dexit : tout est rendu", t_liberation },
		{ "Dwrite : 8 octets", t_ecriture }, { "Dwrite : longueur impaire", t_ecriture_impaire },
		{ "Dwrite : deux écritures de suite", t_ecriture_double }, { "Dwrite : accès mémoire utilisateur", t_ecriture_user },
		{ "Dwrite : count énorme", t_ecriture_enorme }, { "Dwrite : échec de kmalloc", t_ecriture_kmalloc },
		{ "Dwrite : count nul", t_ecriture_vide }, { "Dwrite : pointeur invalide", t_ecriture_mauvaise },
		{ "Dread : tampon court", t_lecture_courte }, { "Dread : longueur et fin de fichier", t_lecture_longue },
		{ "DMA : aucun canal programmé à la main", t_dma_canal },
		{ "DMA : SMI bloqué puis reprise", t_dma_delai }, { "DMA : échec de préparation", t_dma_prep },
		{ "smi_direct_write", t_direct_ecr }, { "smi_direct_read", t_direct_lect }, { "smi_block_write", t_bloc_ecr }, { "smi_block_write : longueur impaire", t_bloc_ecr_impair },
		{ "smi_block_read", t_bloc_lect }, { "smi_block_read : longueur impaire", t_bloc_lect_impair },
		{ "smi_block_read : après une écriture", t_bloc_lect_apres_ecr },
		{ "smi_block_read : délai", t_bloc_lect_delai }, { "Dexit pendant un transfert", t_dexit_actif }, { "Cycle complet sans anomalie", t_cycle } };
	int k = 0, n = ARRAY_SIZE(t);
	for (int i = 0; i < n; i++) k += sim_lancer(t[i].nom, t[i].f);
	k += echecs_init(); n += 14;
	printf("\n%d test(s) sur %d en échec. Simulation fonctionnelle : ne valide ni les timings ni l'électrique.\n", k, n);
	return k != 0;
}
