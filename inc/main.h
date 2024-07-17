#ifndef MAIN_H
#define MAIN_H

#include <bcm_host.h>
#include <stdint.h>
#include <stdlib.h>
#if __DEBUG
	#include <stdio.h>
#else
	#define printf(...) /*printf commenter*/
#endif
#include <unistd.h>
#include <fcntl.h>
#include <signal.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <linux/dma-heap.h>

#define NB_COUNTER		0b10000000000
#define PAGE_SIZE		0x1000
#define BUS_BASE		0x7E000000

void* map_segment(void* addr, uint32_t size);
void unmap_segment(void* addr, uint32_t size);

#endif // !MAIN_H