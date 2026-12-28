#ifndef DMA_H
#define DMA_H

#include <linux/completion.h>
#include <linux/dma-mapping.h>
#include <linux/dmaengine.h>
#include <linux/io.h>
#include <linux/jiffies.h>
#include <linux/of.h>
#include <linux/of_dma.h>
#include <linux/slab.h>

#define PERIPH_BASE		0xFE000000
#define DMA_TIMEOUT_MS	100			// attente max de la fin d'un transfert

// noeud du device tree qui donne le DREQ du SMI (present, meme desactive, dans le noyau Raspberry Pi)
#define DMA_OF_COMPAT	"brcm,bcm2835-smi"
#define DMA_OF_NAME		"rx-tx"

typedef struct{
    volatile void* virtual_addr; 	// Virtual base address of the memory block
    dma_addr_t bus_addr;  			// Bus address of the memory block
	uint32_t size;
} DMAMemHandle_t;

uint8_t dma_init(phys_addr_t dst);
uint8_t dma_start(dma_addr_t src, uint32_t bytes);
uint8_t dma_wait(uint32_t time_out_ms);
DMAMemHandle_t* dma_malloc(unsigned int size);
void dma_free(volatile DMAMemHandle_t* mem);
uint8_t dma_freeAll(void);

#endif // !DMA_H
