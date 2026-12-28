/* init minimal de la VM : charge le module, exerce /dev/KpiSMI, décharge. lancer.sh arrête la VM.
 * Le SMI n'est pas émulé par QEMU : on ne teste ici que l'interface avec le vrai noyau. */
#include <stdio.h>
#include <string.h>
#include <errno.h>
#include <fcntl.h>
#include <unistd.h>
#include <signal.h>
#include <sys/mount.h>
#include <sys/syscall.h>
#include <sys/ioctl.h>
#include <sys/stat.h>

static void res(const char *quoi, long r, int ok) {
	printf("<3>TEST %s : %s (retour %ld, %s)\n", ok ? "OK   " : "ECHEC", quoi, r, r < 0 ? strerror(errno) : "-");
}
int main(void) {
	char b[100]; static char gros[5000];
	void *volatile mauvais = (void *)8;
	mkdir("/dev", 0755); mkdir("/proc", 0755); mkdir("/sys", 0755);
	mount("dev", "/dev", "devtmpfs", 0, ""); mount("proc", "/proc", "proc", 0, ""); mount("sys", "/sys", "sysfs", 0, "");
	if (!freopen("/dev/kmsg", "w", stdout)) return 1;	/* sortie dans le journal du noyau, une ligne par message */
	setvbuf(stdout, NULL, _IOLBF, 1024);
	for (int tour = 1; tour <= 2; tour++) {		/* deux tours : le déchargement doit tout rendre */
		printf("<3>--- tour %d\n", tour);
		int m = open("/KpiSMI.ko", O_RDONLY); long r = syscall(SYS_finit_module, m, "smi_dma_addr=0x7E60000C", 0);	/* noyau standard : adresse bus */
		res("insmod", r, r == 0); close(m);
		if (r) break;
		int f = open("/dev/KpiSMI", O_RDWR); res("open", f, f >= 0); if (f < 0) break;
		memset(b, '#', sizeof b);
		r = read(f, b, 5); res("read 5 octets", r, r == 5 && b[5] == '#' && !memcmp(b, "test ", 5));
		r = read(f, b, 100); res("read suite", r, r == 9);
		r = read(f, b, 100); res("read fin de fichier", r, r == 0);
		r = write(f, "abcd", 4); res("write 4 octets", r, r == 4);
		r = write(f, gros, sizeof gros); res("write 5000 octets, partiel", r, r == 1023);
		r = write(f, mauvais, 4); res("write pointeur invalide", r, r < 0 && errno == EFAULT);
		signal(44, SIG_IGN); r = ioctl(f, _IO('S', 'g'), 0); res("ioctl", r, r == 0);
		close(f);
		r = syscall(SYS_delete_module, "KpiSMI", 0); res("rmmod", r, r == 0); if (r) break;
		res("/dev/KpiSMI disparu", 0, access("/dev/KpiSMI", F_OK) != 0);
	}
	printf("<3>FIN DES TESTS\n"); for (;;) pause();
}
