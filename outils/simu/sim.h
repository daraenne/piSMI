/* Interface entre le matériel simulé (materiel.c), le faux noyau (noyau.c) et les tests. */
#ifndef SIM_H
#define SIM_H
#include <stdint.h>
#include <stddef.h>
#include <stdarg.h>

/* Journal : chaque anomalie porte une clé, que les tests peuvent interroger. */
void sim_log(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
void sim_vlog(const char *fmt, va_list ap);
void sim_err(const char *cle, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
void sim_avert(const char *cle, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
int  sim_nb(const char *cle);           /* occurrences d'une clé ; NULL = toutes les erreurs */

/* Temps : un « tick » par accès registre ou par microseconde d'attente. Aucune valeur temporelle réelle. */
void sim_tick(int n);

/* Matériel */
void *sim_ioremap(uint64_t phys, size_t taille);
int   sim_iounmap(const volatile void *p);
void *sim_ram_alloc(size_t taille, uint64_t *bus);
int   sim_ram_free(void *p, size_t taille, uint64_t bus);
void  sim_canal_reserve(int canal);     /* canal DMA attribué par dmaengine, -1 = aucun */
uint32_t sim_reg(uint32_t phys);        /* lecture sans effet de bord */
int   sim_smi_actif(void);
int   sim_dma_actif(void);
void  sim_dma_lancer(int canal, uint32_t src, uint32_t dst, uint32_t n, void (*fin)(void));
void  sim_dma_arreter(int canal);

/* Transferts vus sur le bus SMI */
typedef struct { uint8_t ecriture, direct, dev, adr; uint16_t data; } sim_bus_t;
extern sim_bus_t sim_bus[8192];
extern int sim_nbus;

/* Mémoire utilisateur : tout accès direct (hors copy_*_user) est signalé. */
#define SIM_USER_TAILLE 65536
char *sim_user(size_t fenetre);         /* fixe la fenêtre autorisée, retourne l'adresse « __user » */
uint8_t *sim_user_vue(void);            /* même mémoire, accessible au test */
size_t sim_user_verif(const void *p, size_t n);  /* octets autorisés à partir de p */

/* Injection : le n-ième appel (1 = premier) de `fonction` échoue. */
void sim_echec(const char *fonction, int n);
int  sim_doit_echouer(const char *fonction);

/* Tests : chacun s'exécute dans son propre processus. */
void sim_check(int ok, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
int  sim_lancer(const char *nom, void (*f)(void));
#endif
