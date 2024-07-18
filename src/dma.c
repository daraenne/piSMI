#include "dma.h"
#include "linux/dma-buf.h"

extern uint32_t periph_addr;
static volatile uint8_t* virt_baseDMA_ptr;
volatile DMACtrlReg_t* virt_DMA_regs;
static volatile DMAEnableReg_t* virt_DMAEN_reg;
static volatile DMAMemHandle_t* dma_cbs;
static int mailbox_fd=0;
volatile DMAMemHandle_t* readBuff;
volatile DMAMemHandle_t* writeBuff;

uint8_t init_dma(void){
	// on utilise que le channel 5 du DMA
	uint8_t dma_chan = 5;

	printf("addr dma = %x\r\n",periph_addr + DMA_BASE);
	virt_baseDMA_ptr = map_segment((void *) periph_addr + DMA_BASE, PAGE_SIZE);
	if(!virt_baseDMA_ptr){
		printf("erreur lors de map_segment pour la base des DMA\r\n");
		return 0;
	}

	virt_DMA_regs = (DMACtrlReg_t *) (virt_baseDMA_ptr + (dma_chan<<8));
	virt_DMAEN_reg = (DMAEnableReg_t *) (virt_baseDMA_ptr + DMA_ENOffsett);
	dma_cbs = dma_malloc(CB_CNT * sizeof(DMA_CB_t));
	if(NULL == dma_cbs){
		printf("erreur lors du malloc pour dma_cbs\r\n");
		return 0;
	}
	readBuff = dma_malloc(READ_CNT * sizeof(uint16_t));
	if(NULL == readBuff){
		printf("erreur lors du malloc pour readBuff\r\n");
		return 0;
	}
	writeBuff = dma_malloc(WRITE_CNT * sizeof(uint16_t));
	if(NULL == writeBuff){
		printf("erreur lors du malloc pour writeBuff\r\n");
		return 0;
	}

	return 1;
}

void dma_setup_smi_DMAcb(uint32_t* src_addr, uint32_t* dst_addr, uint8_t tx_len, uint8_t inc, uint8_t id_cb, uint8_t id_next_cb){
	DMA_CB_t* cb = (DMA_CB_t*) ((uint32_t*) dma_cbs->virtual_addr + (id_cb-1));
	cb->tx_info.no_wide_burst = 0;//1;
	cb->tx_info.wait_resp = 0;//1;
	cb->tx_info.dest_dreq = 0;//1;
	cb->tx_info.permap = 0;//4;
	cb->src_addr = (uint32_t) src_addr;
	usleep(10);
	cb->dst_addr = (uint32_t) dst_addr;
	cb->tx_len = tx_len;
	cb->tx_info.dest_inc = (inc & 2)>>1;
	cb->tx_info.src_inc = (inc & 1);

	cb->next_cb = (!id_next_cb)? 0 : (uint32_t) dma_cbs->bus_addr + (id_next_cb-1);
}

void start_dma(uint8_t id_cb){
	virt_DMAEN_reg->EN5 = 1;
	virt_DMA_regs->cs.reset = 1;
	virt_DMA_regs->cb_addr = (uint32_t) dma_cbs->bus_addr + (id_cb-1);
	virt_DMA_regs->cs.end = 1;
	virt_DMA_regs->cs.active = 1;


	volatile DMA_CB_t* cb = (uint32_t*) dma_cbs->virtual_addr + (id_cb-1);
	printf("affichage de dma_cbs->virt_addr :\r\n");
	printf("cb->tx_info : ");
	for(uint8_t i=0; i<32; i++) printf("%d", (cb->tx_info.reg>>i)&1);
	printf("\r\ncb->src_addr : %x\r\n", cb->src_addr);
	printf("cb->dst_addr : %x\r\n", cb->dst_addr);
	printf("cb->tx_len : %x\r\n", cb->tx_len);
	printf("cb->stride : %x\r\n", cb->stride);
	printf("cb->next_cb : %x\r\n", cb->next_cb);
	printf("cb->debug : %x\r\n", cb->debug);
	sleep(1);
	printf("affichage de virt_DMA_regs->cb_addr :\r\n");

	printf("cb->tx_info : ");
	for(uint8_t i=0; i<32; i++) printf("%d", (virt_DMA_regs->tx_info.reg>>i)&1);
	printf("\r\ncb->src_addr : %x\r\n", virt_DMA_regs->src_addr);
	printf("cb->dst_addr : %x\r\n", virt_DMA_regs->dst_addr);
	printf("cb->tx_len : %x\r\n", virt_DMA_regs->tx_len);
	printf("cb->stride : %x\r\n", virt_DMA_regs->stride);
	printf("cb->next_cb : %x\r\n", virt_DMA_regs->next_cb);
	printf("cb->debug : ");
	for(int8_t i=28; i>=0; i--) printf("%d", (virt_DMA_regs->debug>>i)&1);
	printf("\r\n");
}

DMAMemHandle_t* dma_malloc(unsigned int size){
	if(!mailbox_fd) mailbox_fd = mbox_open();
	
    // Make `size` a multiple of PAGE_SIZE
    // size = ((size + PAGE_SIZE - 1) / PAGE_SIZE) * PAGE_SIZE;

    DMAMemHandle_t* mem = (DMAMemHandle_t *) malloc(sizeof(DMAMemHandle_t));
    mem->mb_handle = 	mem_alloc(mailbox_fd, size, PAGE_SIZE, MEM_FLAG_L1_NONALLOCATING /*| MEM_FLAG_HINT_PERMALOCK*/);
    mem->bus_addr = 	mem_lock(mailbox_fd, mem->mb_handle);
    mem->virtual_addr = map_segment((void *) BUS_TO_PHYS(mem->bus_addr), size);
    mem->size = size;

    return mem;
}

void dma_free(DMAMemHandle_t* mem){
    unmap_segment(mem->virtual_addr, mem->size);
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

#define __print_dma(reg) do{ printf(#reg " : %3d   ", reg); }while(0);
void disp_dma(void){
	__print_dma(virt_DMAEN_reg->EN0);
	__print_dma(virt_DMAEN_reg->EN1);
	__print_dma(virt_DMAEN_reg->EN2);
	__print_dma(virt_DMAEN_reg->EN3);
	__print_dma(virt_DMAEN_reg->EN4);
	__print_dma(virt_DMAEN_reg->EN5);
	__print_dma(virt_DMAEN_reg->EN6);
	__print_dma(virt_DMAEN_reg->EN7);
	__print_dma(virt_DMAEN_reg->EN8);
	__print_dma(virt_DMAEN_reg->EN9);
	__print_dma(virt_DMAEN_reg->EN10);
	__print_dma(virt_DMAEN_reg->EN11);
	__print_dma(virt_DMAEN_reg->EN12);
	__print_dma(virt_DMAEN_reg->EN13);
	__print_dma(virt_DMAEN_reg->EN14);
	printf("\r\n");
	__print_dma(virt_DMAEN_reg->PAGE);
	__print_dma(virt_DMAEN_reg->PAGELITE);
	printf("\r\n");

	__print_dma(virt_DMA_regs->cs.disdebug);
	__print_dma(virt_DMA_regs->cs.wait_for_outstanding_writes);
	__print_dma(virt_DMA_regs->cs.panic_priority);
	__print_dma(virt_DMA_regs->cs.priority);
	__print_dma(virt_DMA_regs->cs.error);
	__print_dma(virt_DMA_regs->cs.wait_for_outstanding_writes);
	__print_dma(virt_DMA_regs->cs.dreq_stop_dma);
	__print_dma(virt_DMA_regs->cs.paused);
	__print_dma(virt_DMA_regs->cs.dreq);
	__print_dma(virt_DMA_regs->cs.interrupt);
	__print_dma(virt_DMA_regs->cs.end);
	__print_dma(virt_DMA_regs->cs.active);
	printf("\r\n");

	__print_dma(virt_DMA_regs->cb_addr);
	printf("\r\n");

	printf("cb->tx_info : ");
	for(uint8_t i=0; i<32; i++) printf("%d", (virt_DMA_regs->tx_info.reg>>i)&1);
	printf("\r\ncb->src_addr : %x\r\n", virt_DMA_regs->src_addr);
	printf("cb->dst_addr : %x\r\n", virt_DMA_regs->dst_addr);
	printf("cb->tx_len : %x\r\n", virt_DMA_regs->tx_len);
	printf("cb->stride : %x\r\n", virt_DMA_regs->stride);
	printf("cb->next_cb : %x\r\n", virt_DMA_regs->next_cb);
	printf("cb->debug : ");
	for(int8_t i=28; i>=0; i--) printf("%d", (virt_DMA_regs->debug>>i)&1);
}