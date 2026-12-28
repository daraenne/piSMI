/* Faux noyau : les fonctions appelées par le module, avec suivi des ressources non rendues. */
#include <sim_noyau.h>
#include "sim.h"
#include <sanitizer/asan_interface.h>
void *malloc(size_t); void free(void *);

#define KMALLOC_MAX (4u << 20)

/* ---------- suivi des ressources ---------- */
enum { R_KMALLOC, R_IOREMAP, R_COHERENT, R_CANAL, R_REGION, R_CLASSE, R_DEVICE, R_CDEV, R_NOEUD, NR };
static const char *noms[NR] = { "kmalloc", "ioremap", "dma_alloc_coherent", "canal DMA", "numéro de périphérique", "classe", "device", "cdev", "nœud device tree" };
static int compte[NR];
int sim_ressources(void) {
	int n = 0;
	for (int i = 0; i < NR; i++) if (compte[i]) { sim_log("non rendu : %s x%d", noms[i], compte[i]); n += compte[i]; }
	return n;
}

int printk(const char *fmt, ...) {
	va_list ap; va_start(ap, fmt); sim_vlog(fmt[0] == 1 ? fmt + 2 : fmt, ap); va_end(ap); return 0;
}

/* ---------- mémoire : zone interdite de 64 octets derrière chaque bloc ---------- */
void *kmalloc(size_t n, gfp_t f) {
	(void)f;
	if (sim_doit_echouer("kmalloc")) return NULL;
	if (n > KMALLOC_MAX) { sim_err("kmalloc-taille", "kmalloc(%zu) : au-delà du maximum, retourne NULL", n); return NULL; }
	size_t *p = malloc(n + 64 + 16);
	if (!p) return NULL;
	p[0] = n; memset(p + 2, 0x5A, n);
	__asan_poison_memory_region((char *)(p + 2) + n, 64);
	compte[R_KMALLOC]++; return p + 2;
}
void *kzalloc(size_t n, gfp_t f) { void *p = kmalloc(n, f); if (p) memset(p, 0, n); return p; }
void *kmalloc_array(size_t n, size_t t, gfp_t f) { return t && n > (size_t)-1 / t ? NULL : kmalloc(n * t, f); }
void kfree(const void *p) {
	if (!p) return;
	size_t *q = (size_t *)p - 2;
	__asan_unpoison_memory_region((char *)p + q[0], 64);
	compte[R_KMALLOC]--; free(q);
}
unsigned long copy_to_user(void *to, const void *from, unsigned long n) {
	size_t ok = sim_user_verif(to, n);
	if (ok < n) sim_err("user-debord", "copy_to_user de %lu octets, %zu autorisés", n, ok);
	memcpy(sim_user_vue() + ((char *)to - sim_user(SIM_USER_TAILLE)), from, ok); return n - ok;
}
unsigned long copy_from_user(void *to, const void *from, unsigned long n) {
	size_t ok = sim_user_verif(from, n);
	if (ok < n) sim_err("user-debord", "copy_from_user de %lu octets, %zu autorisés", n, ok);
	memcpy(to, sim_user_vue() + ((const char *)from - sim_user(SIM_USER_TAILLE)), ok); return n - ok;
}
ssize_t simple_read_from_buffer(void *to, size_t count, loff_t *ppos, const void *from, size_t available) {
	loff_t pos = *ppos;
	if (pos < 0) return -EINVAL;
	if ((size_t)pos >= available || !count) return 0;
	if (count > available - pos) count = available - pos;
	size_t rate = copy_to_user(to, (const char *)from + pos, count);
	if (rate == count) return -EFAULT;
	*ppos = pos + count - rate; return count - rate;
}
void *ioremap(phys_addr_t a, size_t n) {
	if (sim_doit_echouer("ioremap")) return NULL;
	void *p = sim_ioremap(a, n); if (p) compte[R_IOREMAP]++; return p;
}
void iounmap(volatile void *p) {
	if (sim_iounmap(p)) compte[R_IOREMAP]--; else sim_err("iounmap", "iounmap(%p) : adresse non mappée", (void *)p);
}

void udelay(unsigned long us) { sim_tick(us); }
void usleep_range(unsigned long min, unsigned long max) { (void)max; sim_tick(min); }
void msleep(unsigned ms) { sim_tick(ms * 1000); }
void cpu_relax(void) { sim_tick(1); }
void mutex_lock(struct mutex *m) { if (m->pris) sim_err("verrou", "mutex déjà pris : interblocage"); m->pris = 1; }
int mutex_lock_interruptible(struct mutex *m) { mutex_lock(m); return 0; }
void mutex_unlock(struct mutex *m) { if (!m->pris) sim_err("verrou", "mutex_unlock sans verrou"); m->pris = 0; }

/* ---------- périphérique caractère ---------- */
#define DEVNO MKDEV(236, 0)
struct class { int bidon; };
static struct class classe; static struct device device_pi, device_dma;
static const struct file_operations *fops_enreg;
const struct file_operations *sim_fops(void) { return fops_enreg; }

int alloc_chrdev_region(dev_t *d, unsigned premier, unsigned n, const char *nom) {
	(void)premier; (void)n; (void)nom;
	if (sim_doit_echouer("alloc_chrdev_region")) return -EBUSY;
	*d = DEVNO; compte[R_REGION]++; return 0;
}
void unregister_chrdev_region(dev_t d, unsigned n) {
	if (d == DEVNO && n == 1) compte[R_REGION]--; else sim_err("chrdev", "unregister_chrdev_region(%u,%u) inconnu", d, n);
}
void unregister_chrdev(unsigned major, const char *nom) {
	sim_err("chrdev", "unregister_chrdev(major=%u, \"%s\") ne libère pas un numéro pris par alloc_chrdev_region", major, nom);
}
struct class *class_create(const char *nom) {
	(void)nom; if (sim_doit_echouer("class_create")) return ERR_PTR(-ENOMEM);
	compte[R_CLASSE]++; return &classe;
}
void class_destroy(const struct class *c) { if (c == &classe) compte[R_CLASSE]--; else sim_err("classe", "class_destroy(%p)", (const void *)c); }
struct device *device_create(const struct class *c, struct device *parent, dev_t d, void *data, const char *fmt, ...) {
	(void)parent; (void)data; (void)fmt;
	if (sim_doit_echouer("device_create")) return ERR_PTR(-ENOMEM);
	if (c != &classe || d != DEVNO) { sim_err("classe", "device_create avec une classe invalide (%p)", (const void *)c); return ERR_PTR(-EINVAL); }
	compte[R_DEVICE]++; return &device_pi;
}
void device_destroy(const struct class *c, dev_t d) {
	if (c == &classe && d == DEVNO && compte[R_DEVICE]) compte[R_DEVICE]--; else sim_err("classe", "device_destroy invalide");
}
void cdev_init(struct cdev *c, const struct file_operations *f) { c->ops = f; }
int cdev_add(struct cdev *c, dev_t d, unsigned n) {
	(void)n; if (sim_doit_echouer("cdev_add")) return -ENOMEM;
	c->dev = d; fops_enreg = c->ops; compte[R_CDEV]++; return 0;
}
void cdev_del(struct cdev *c) { (void)c; if (compte[R_CDEV]) compte[R_CDEV]--; else sim_err("cdev", "cdev_del sans cdev_add"); }

/* ---------- DMA ---------- */
void *dma_alloc_coherent(struct device *d, size_t n, dma_addr_t *bus, gfp_t f) {
	(void)f; if (sim_doit_echouer("dma_alloc_coherent")) return NULL;
	if (d != &device_dma) sim_err("dma-device", "dma_alloc_coherent sur un device inconnu");
	void *p = sim_ram_alloc(n, bus); if (p) compte[R_COHERENT]++; return p;
}
void dma_free_coherent(struct device *d, size_t n, void *p, dma_addr_t bus) {
	(void)d; if (sim_ram_free(p, n, bus)) compte[R_COHERENT]--; else sim_err("dma-free", "dma_free_coherent(%p) : bloc inconnu", p);
}
void dmam_free_coherent(struct device *d, size_t n, void *p, dma_addr_t bus) {
	/* le vrai libère le bloc, puis WARN_ON : aucune ressource « devres » ne correspond */
	sim_err("dmam", "dmam_free_coherent sur un bloc alloué par dma_alloc_coherent");
	dma_free_coherent(d, n, p, bus);
}
/* canal 2 attribué ; chan_id est un ordre d'enregistrement, pas le numéro matériel */
#define CANAL 2
static struct dma_device dmadev = { &device_dma };
static struct dma_chan canal = { &dmadev, 1 };
static struct device_node noeud_smi;
static struct dma_slave_config cfg;
static struct { struct dma_async_tx_descriptor d; uint32_t src, n; int etat; } desc;	/* 1 préparé, 2 soumis, 3 lancé */

struct device_node *of_find_compatible_node(struct device_node *de, const char *type, const char *compat) {
	(void)de; (void)type;
	if (sim_doit_echouer("of_find_compatible_node") || strcmp(compat, "brcm,bcm2835-smi")) return NULL;
	compte[R_NOEUD]++; return &noeud_smi;
}
void of_node_put(struct device_node *n) { if (n) compte[R_NOEUD]--; }
struct dma_chan *of_dma_request_slave_channel(struct device_node *n, const char *nom) {
	if (sim_doit_echouer("of_dma_request_slave_channel") || n != &noeud_smi || strcmp(nom, "rx-tx")) return ERR_PTR(-ENODEV);
	compte[R_CANAL]++; sim_canal_reserve(CANAL); return &canal;
}
int dmaengine_slave_config(struct dma_chan *c, struct dma_slave_config *k) {
	(void)c; if (sim_doit_echouer("dmaengine_slave_config")) return -EINVAL;
	cfg = *k; return 0;
}
struct dma_async_tx_descriptor *dmaengine_prep_slave_single(struct dma_chan *c, dma_addr_t a, size_t n, enum dma_transfer_direction d, unsigned long f) {
	(void)f;
	if (sim_doit_echouer("dmaengine_prep_slave_single")) return NULL;
	if (c != &canal || d != DMA_MEM_TO_DEV || cfg.dst_addr_width != DMA_SLAVE_BUSWIDTH_4_BYTES || !n) return NULL;
	if (desc.etat == 3 && sim_dma_actif()) sim_err("dma-actif", "nouveau transfert préparé avant la fin du précédent");
	memset(&desc, 0, sizeof desc); desc.src = a; desc.n = n; desc.etat = 1; return &desc.d;
}
dma_cookie_t dmaengine_submit(struct dma_async_tx_descriptor *d) { (void)d; desc.etat = 2; return 1; }
int dma_submit_error(dma_cookie_t c) { return c < 0 ? c : 0; }
static void dma_termine(void) { if (desc.d.callback) desc.d.callback(desc.d.callback_param); }
void dma_async_issue_pending(struct dma_chan *c) {
	(void)c; if (desc.etat != 2) { sim_err("dma-ordre", "issue_pending sans descripteur soumis"); return; }
	/* le pilote DMA du noyau Raspberry Pi convertit l'adresse physique en adresse bus */
	if (cfg.dst_addr != 0xFE60000Cu) sim_err("dma-dst", "dst_addr=0x%llx n'est pas l'adresse physique de SMI_D", (unsigned long long)cfg.dst_addr);
	if (desc.n & 3) sim_err("dma-longueur", "%u octets : pas un multiple de 4", desc.n);
	desc.etat = 3; sim_dma_lancer(CANAL, desc.src, cfg.dst_addr - 0x80000000u, desc.n, dma_termine);
}
int dmaengine_terminate_sync(struct dma_chan *c) { (void)c; sim_dma_arreter(CANAL); desc.etat = 0; return 0; }
void complete(struct completion *c) { c->done++; }
void reinit_completion(struct completion *c) { c->done = 0; }
unsigned long msecs_to_jiffies(unsigned ms) { return ms; }
unsigned long wait_for_completion_timeout(struct completion *c, unsigned long j) {
	for (unsigned long i = 0; i < j * 1000; i++) { if (c->done) { c->done--; return j - i / 1000; } sim_tick(1); }
	return 0;
}
void dma_release_channel(struct dma_chan *c) {
	if (c == &canal && compte[R_CANAL]) { compte[R_CANAL]--; sim_canal_reserve(-1); } else sim_err("dma-canal", "dma_release_channel(%p)", (void *)c);
}

static struct task_struct tache = { 1234 };
struct task_struct *get_current(void) { return &tache; }
int send_sig_info(int sig, struct kernel_siginfo *i, struct task_struct *t) { (void)i; sim_log("signal %d vers %d", sig, t->pid); return 0; }
