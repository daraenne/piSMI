#include "dma.h"

extern uint32_t periph_addr;
static volatile uint8_t* virt_baseDMA_ptr;
static volatile DMACtrlReg_t* virt_DMA_regs;
static volatile DMAEnableReg_t* virt_DMAEN_reg;
static volatile DMAMemHandle_t* dma_cbs;
volatile DMAMemHandle_t* readBuff;
volatile DMAMemHandle_t* writeBuff;
static int mailbox_fd=0;

uint8_t init_dma(void){
	// on utilise que le channel 5 du DMA
	uint8_t dma_chan = 5;

	printf("addr dma = %x\r\n",periph_addr + DMA_BASE);
	virt_baseDMA_ptr = map_segment((void *) periph_addr + DMA_BASE, PAGE_SIZE);
	if(!virt_baseDMA_ptr){
		printf("erreur lors de map_segment pour la base des DMA\r\n");
		return NULL;
	}

	virt_DMA_regs = (DMACtrlReg_t *) (virt_baseDMA_ptr + (dma_chan<<8));
	virt_DMAEN_reg = (DMAEnableReg_t *) (virt_baseDMA_ptr + DMA_ENOffsett);
	dma_cbs = dma_malloc(CB_CNT * sizeof(DMA_CB_t));
	if(NULL == dma_cbs){
		printf("erreur lors du malloc pour dma_cbs\r\n");
		return NULL;
	}
	readBuff = dma_malloc(READ_CNT * sizeof(uint16_t));
	if(NULL == readBuff){
		printf("erreur lors du malloc pour readBuff\r\n");
		return NULL;
	}
	writeBuff = dma_malloc(WRITE_CNT * sizeof(uint16_t));
	if(NULL == writeBuff){
		printf("erreur lors du malloc pour writeBuff\r\n");
		return NULL;
	}

	return 1;
}

void dma_setup_cb(uint32_t* src_addr, uint32_t* dst_addr, uint8_t tx_len, uint8_t inc, uint8_t next_cb, uint8_t write){
	DMA_CB_t* cb = (DMA_CB_t*) dma_cbs->virtual_addr + write;
	printf("cb = virt : %x || bus : %x\r\n",cb , (DMA_CB_t*) dma_cbs->bus_addr + write);
	cb->tx_info.no_wide_burst = 0;//1;
	cb->tx_info.wait_resp = 0;//1;
	cb->tx_info.dest_dreq = 0;//1;
	cb->tx_info.permap = 0;//4;
	cb->src_addr = src_addr;
	cb->dst_addr = dst_addr;
	cb->tx_len = tx_len;
	cb->tx_info.dest_inc = (inc & 2);
	cb->tx_info.src_inc = (inc & 1);
	switch(next_cb){
		case 0: cb->next_cb = 0;
		case 1: cb->next_cb = (DMA_CB_t*) dma_cbs->bus_addr + write;
		case 2: cb->next_cb = (DMA_CB_t*) dma_cbs->bus_addr + (!write);
	}
	printf("cb->next_cb = %x\r\n",cb->next_cb);
}

void start_dma(uint8_t write){
	virt_DMAEN_reg->EN5 = 1;
	virt_DMA_regs->cb_addr = (DMA_CB_t*) dma_cbs->bus_addr + write;
	virt_DMA_regs->cs.end = 1;
	virt_DMA_regs->cs.reset = 1;
	virt_DMA_regs->cs.active = 1;
}

DMAMemHandle_t* dma_malloc(unsigned int size){
	if(!mailbox_fd) mailbox_fd = mbox_open();
	
    // Make `size` a multiple of PAGE_SIZE
    size = ((size + PAGE_SIZE - 1) / PAGE_SIZE) * PAGE_SIZE;

    DMAMemHandle_t* mem = (DMAMemHandle_t *) malloc(sizeof(DMAMemHandle_t));

    mem->mb_handle = 	mem_alloc(mailbox_fd, size, PAGE_SIZE, (1 << 2) | (2 << 2));
    mem->bus_addr = 	mem_lock(mailbox_fd, mem->mb_handle);
    mem->virtual_addr = mapmem(BUS_TO_PHYS(mem->bus_addr), size);
    mem->size = size;

    return mem;
}

void dma_free(DMAMemHandle_t* mem){
    unmapmem(mem->virtual_addr, mem->size);
    mem_unlock(mailbox_fd, mem->mb_handle);
    mem_free(mailbox_fd, mem->mb_handle);
    mem->virtual_addr = NULL;
}

uint8_t dma_freeAll(void){
	dma_free(readBuff);
	dma_free(writeBuff);
	dma_free(dma_cbs);
	unmap_segment(virt_baseDMA_ptr, PAGE_SIZE);
	return 1;
}