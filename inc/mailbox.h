/*
	Original:
	https://github.com/raspberrypi/userland/blob/master/host_applications/linux/apps/hello_pi/hello_fft/mailbox.c
*/
#include "main.h"
#include <linux/ioctl.h>

#define MAJOR_NUM 100
#define IOCTL_MBOX_PROPERTY _IOWR(MAJOR_NUM, 0, char *)
#define DEVICE_FILE_NAME "/dev/vcio"

#define PROCESS_REQUEST 0x00000000
#define END_TAG			0x00000000

#define MEM_ALLOCATE 	0x3000C
#define MEM_LOCK 		0x3000D
#define MEM_UNLOCK 		0x3000E
#define MEM_FREE 		0x3000F

#define MEM_FLAG_DISCARDABLE  		(1 << 0)
#define MEM_FLAG_NORMAL       		(0 << 2) // normal allocating alias. Don't use from ARM
#define MEM_FLAG_DIRECT       		(1 << 2) // 0xC alias uncached
#define MEM_FLAG_COHERENT     		(2 << 2) // 0x8 alias. Non-allocating in L2 but coherent
#define MEM_FLAG_L1_NONALLOCATING 	(MEM_FLAG_DIRECT | MEM_FLAG_COHERENT) // Allocating in L2
#define MEM_FLAG_ZERO         		(1 << 4) // initialise buffer to all zeros
#define MEM_FLAG_NO_INIT      		(1 << 5) // don't initialise (default is initialise to all ones)
#define MEM_FLAG_HINT_PERMALOCK 	(1 << 6) // Likely to be locked for long periods of time

int mbox_open(void);
void mbox_close(int file_desc);

unsigned mem_alloc(int file_desc, unsigned size, unsigned align, unsigned flags);
unsigned mem_free(int file_desc, unsigned handle);
unsigned mem_lock(int file_desc, unsigned handle);
unsigned mem_unlock(int file_desc, unsigned handle);
