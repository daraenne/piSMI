/* Sous-ensemble de l'API noyau (signatures de Linux >= 6.4) utilisé par le module.
 * Tous les faux linux/xxx.h incluent ce fichier : un #include manquant dans le module n'est
 * donc PAS détecté ici. */
#ifndef SIM_NOYAU_H
#define SIM_NOYAU_H
#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>
#include <string.h>

typedef uint8_t u8; typedef uint16_t u16; typedef uint32_t u32; typedef uint64_t u64;
typedef long ssize_t;
typedef long long loff_t;
typedef u32 dev_t;
typedef u64 dma_addr_t;
typedef u64 phys_addr_t;
typedef unsigned gfp_t;
#define __user
#define __iomem
#define __maybe_unused __attribute__((unused))
#define __init
#define __exit
#define GFP_KERNEL 0xcc0u
#define PAGE_SIZE 4096UL
#define BIT(n) (1UL << (n))

#define ENOMEM 12
#define EFAULT 14
#define EBUSY 16
#define ENODEV 19
#define EINVAL 22
#define EIO 5
#define ETIMEDOUT 110
#define MAX_ERRNO 4095
static inline void *ERR_PTR(long e) { return (void *)e; }
static inline long PTR_ERR(const void *p) { return (long)p; }
static inline bool IS_ERR(const void *p) { return (unsigned long)p >= (unsigned long)-MAX_ERRNO; }
static inline bool IS_ERR_OR_NULL(const void *p) { return !p || IS_ERR(p); }
#define min_t(t, a, b) ((t)(a) < (t)(b) ? (t)(a) : (t)(b))
#define ALIGN(x, a) (((x) + (a) - 1) & ~((__typeof__(x))(a) - 1))
#define ARRAY_SIZE(a) (sizeof(a) / sizeof((a)[0]))

/* printk */
#define KERN_ERR "\0013"
#define KERN_WARNING "\0014"
#define KERN_NOTICE "\0015"
#define KERN_INFO "\0016"
#define KERN_DEBUG "\0017"
int printk(const char *fmt, ...) __attribute__((format(printf, 1, 2)));

/* mémoire */
void *kmalloc(size_t n, gfp_t f);
void *kzalloc(size_t n, gfp_t f);
void *kmalloc_array(size_t n, size_t t, gfp_t f);
void kfree(const void *p);
unsigned long copy_to_user(void __user *to, const void *from, unsigned long n);
unsigned long copy_from_user(void *to, const void __user *from, unsigned long n);
ssize_t simple_read_from_buffer(void __user *to, size_t count, loff_t *ppos, const void *from, size_t available);
void __iomem *ioremap(phys_addr_t a, size_t n);
void iounmap(volatile void __iomem *p);

/* temps */
void udelay(unsigned long us);
void usleep_range(unsigned long min, unsigned long max);
void msleep(unsigned ms);
void cpu_relax(void);

/* verrou */
struct mutex { int pris; };
#define DEFINE_MUTEX(m) struct mutex m = { 0 }
void mutex_lock(struct mutex *m);
int mutex_lock_interruptible(struct mutex *m);
void mutex_unlock(struct mutex *m);

/* périphérique caractère */
struct module;
#define THIS_MODULE ((struct module *)0)
struct inode { int bidon; };
struct file { void *private_data; loff_t f_pos; };
struct file_operations {
	struct module *owner;
	ssize_t (*read)(struct file *, char __user *, size_t, loff_t *);
	ssize_t (*write)(struct file *, const char __user *, size_t, loff_t *);
	long (*unlocked_ioctl)(struct file *, unsigned int, unsigned long);
	int (*open)(struct inode *, struct file *);
	int (*release)(struct inode *, struct file *);
};
struct cdev { const struct file_operations *ops; dev_t dev; };
struct class; struct device { int bidon; };
#define MKDEV(ma, mi) (((dev_t)(ma) << 20) | (mi))
#define MAJOR(d) ((unsigned)((d) >> 20))
#define MINOR(d) ((unsigned)((d) & 0xfffff))
int alloc_chrdev_region(dev_t *d, unsigned premier, unsigned n, const char *nom);
void unregister_chrdev_region(dev_t d, unsigned n);
void unregister_chrdev(unsigned major, const char *nom);
struct class *class_create(const char *nom);
void class_destroy(const struct class *c);
struct device *device_create(const struct class *c, struct device *parent, dev_t d, void *data, const char *fmt, ...);
void device_destroy(const struct class *c, dev_t d);
void cdev_init(struct cdev *c, const struct file_operations *f);
int cdev_add(struct cdev *c, dev_t d, unsigned n);
void cdev_del(struct cdev *c);

/* DMA */
void *dma_alloc_coherent(struct device *d, size_t n, dma_addr_t *bus, gfp_t f);
void dma_free_coherent(struct device *d, size_t n, void *p, dma_addr_t bus);
void dmam_free_coherent(struct device *d, size_t n, void *p, dma_addr_t bus);
enum dma_transaction_type { DMA_MEMCPY, DMA_XOR, DMA_PQ, DMA_XOR_VAL, DMA_PQ_VAL, DMA_MEMSET, DMA_MEMSET_SG,
	DMA_INTERRUPT, DMA_PRIVATE, DMA_ASYNC_TX, DMA_SLAVE, DMA_CYCLIC, DMA_TX_TYPE_END };
typedef struct { unsigned long bits[1]; } dma_cap_mask_t;
#define dma_cap_zero(m) ((m).bits[0] = 0)
#define dma_cap_set(t, m) ((m).bits[0] |= 1UL << (t))
struct dma_device { struct device *dev; };
struct dma_chan { struct dma_device *device; int chan_id; };
/* dmaengine : le canal vient du device tree, comme avec le noyau Raspberry Pi */
struct device_node { int bidon; };
struct device_node *of_find_compatible_node(struct device_node *de, const char *type, const char *compat);
void of_node_put(struct device_node *n);
struct dma_chan *of_dma_request_slave_channel(struct device_node *n, const char *nom);
enum dma_transfer_direction { DMA_MEM_TO_MEM, DMA_MEM_TO_DEV, DMA_DEV_TO_MEM };
enum dma_slave_buswidth { DMA_SLAVE_BUSWIDTH_4_BYTES = 4 };
struct dma_slave_config { enum dma_transfer_direction direction; phys_addr_t src_addr, dst_addr; enum dma_slave_buswidth src_addr_width, dst_addr_width; };
#define DMA_PREP_INTERRUPT 1
#define DMA_CTRL_ACK 2
typedef int dma_cookie_t;
struct dma_async_tx_descriptor { void (*callback)(void *); void *callback_param; };
int dmaengine_slave_config(struct dma_chan *c, struct dma_slave_config *cfg);
struct dma_async_tx_descriptor *dmaengine_prep_slave_single(struct dma_chan *c, dma_addr_t a, size_t n, enum dma_transfer_direction d, unsigned long f);
dma_cookie_t dmaengine_submit(struct dma_async_tx_descriptor *d);
int dma_submit_error(dma_cookie_t c);
void dma_async_issue_pending(struct dma_chan *c);
int dmaengine_terminate_sync(struct dma_chan *c);
struct completion { volatile unsigned done; };
#define DECLARE_COMPLETION(c) struct completion c = { 0 }
void complete(struct completion *c);
void reinit_completion(struct completion *c);
unsigned long wait_for_completion_timeout(struct completion *c, unsigned long jiffies);
unsigned long msecs_to_jiffies(unsigned ms);
void dma_release_channel(struct dma_chan *c);

/* signaux, interruptions, ioctl */
struct task_struct { int pid; };
struct siginfo { int si_signo, si_errno, si_code; };
struct kernel_siginfo { int si_signo, si_errno, si_code; };
#define SI_QUEUE (-1)
struct task_struct *get_current(void);
int send_sig_info(int sig, struct kernel_siginfo *i, struct task_struct *t);
typedef enum irqreturn { IRQ_NONE, IRQ_HANDLED } irqreturn_t;
typedef irqreturn_t (*irq_handler_t)(int, void *);
#define GPIO_DYNAMIC_BASE 512
#define _IO(type, nr) (((type) << 8) | (nr))

#define module_param(n, t, p)
#define MODULE_PARM_DESC(n, t)
#define MODULE_LICENSE(x)
#define MODULE_AUTHOR(x)
#define MODULE_DESCRIPTION(x)
/* Dinit et Dexit sont static : ces macros en donnent l'accès au test, sans toucher au module. */
#define module_init(f) int sim_module_init(void) { return f(); }
#define module_exit(f) void sim_module_exit(void) { f(); }
int sim_module_init(void);
void sim_module_exit(void);

/* côté test */
const struct file_operations *sim_fops(void);
int sim_ressources(void);	/* ressources non rendues, listées dans le journal */
#endif
