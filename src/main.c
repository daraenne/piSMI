#include "gpio.h"
#include "smi.h"
#include "main.h"
#include "dma.h"

#define setupPeriphs(func) if(!func()){ printf(#func " failed\r\n"); return EXIT_FAILURE; }	// macro pour l'initialisation des peripheriques

extern volatile DMACtrlReg_t* virt_DMA_regs;
uint32_t periph_addr;

void freeAtEnd(void){
	// free allocated memory
	printf("\r\n");
	gpio_freeAll();
	printf("gpio free successful\r\n");
	smi_freeAll();
	printf("smi  free successful\r\n");
	dma_freeAll();
	printf("dma  free successful\r\n");
	exit(1);
}

int main(void){
start:
	signal(SIGINT, freeAtEnd);
	periph_addr = bcm_host_get_peripheral_address();
	printf("periph addr : %x\r\n", periph_addr);

	setupPeriphs(init_gpio);
	setupPeriphs(init_smi_clk);
	setupPeriphs(setup_smi);
	setupPeriphs(init_dma);
	uint16_t count[NB_COUNTER];
	for(uint16_t i = 0; i<NB_COUNTER;i++) {
		count[i] = i;
		// printf("count[%d] = 0x%x\r\n", i, count[i]);
	}
	
	set_smi_timing(0, 0, 10, 20, 10, 1);
	uint8_t smi_addr = 0b1010;
	uint8_t choice[100];

	printf("r -> restart\r\n");
	printf("d -> dma write\r\n");
	printf("\t s -> smi\r\n");
	printf("\t c -> char\r\n");
	printf("s -> block smi write\r\n");
	printf("ps -> print smi registers\r\n");
	printf("q -> quit\r\n");
	while(1){
		smi_addr ^= 0b1111;
		printf("choose or type h for help : ");
		scanf("%s",choice);
		fflush(stdin);
		if(choice[0] == 'd'){
			if(choice[1] == 's'){
				uint32_t tab1[16] = {1<<0, 1<<1, 1<<2, 1<<3, 1<<4, 1<<5, 1<<6, 1<<7, 0<<8, 1<<9};
				uint32_t tab2[1024];
				smi_dma_write(0, 10 * sizeof(uint32_t), tab1, smi_addr, 0, 20);
				for(uint16_t i=0; i<1024; i++) tab2[i] = i;
				smi_dma_write(0, 1024 * sizeof(uint32_t), tab2, smi_addr, 0, 20);
			}else if(choice[1] == 'c'){
				volatile DMAMemHandle_t* _test = dma_malloc(5 * sizeof(uint8_t));
				((uint8_t*) _test->virtual_addr)[0] = 't';((uint8_t*) _test->virtual_addr)[1] = 'e';((uint8_t*) _test->virtual_addr)[2] = 's';((uint8_t*) _test->virtual_addr)[3] = 't';((uint8_t*) _test->virtual_addr)[4] = '\0';
				printf("_test->virtual_addr = %s\r\n", _test->virtual_addr);
				
				volatile DMAMemHandle_t* _testres = dma_malloc(5 * sizeof(uint8_t));
				((uint8_t*) _testres->virtual_addr)[0] = '0';((uint8_t*) _testres->virtual_addr)[1] = '0';((uint8_t*) _testres->virtual_addr)[2] = '0';((uint8_t*) _testres->virtual_addr)[3] = '0';((uint8_t*) _testres->virtual_addr)[4] = '\0';
				printf("_testres->virtual_addr = %s\r\n", _testres->virtual_addr);
				
				DMA_CB_t cb_testChar = {.src_addr=_test->bus_addr, .dst_addr=_testres->bus_addr, .tx_info.dest_inc=1, .tx_info.src_inc=1, .next_cb=0, .tx_len=5,};
				dma_setup_CB(1, cb_testChar);
				start_dma(1);
				sleep(1);
				printf("_testres->virtual_addr = %s\r\n", _testres->virtual_addr);
				dma_free(_test);
				dma_free(_testres);
			}
		}else if(choice[0] == 's'){
			smi_block_write(0, NB_COUNTER, count, smi_addr, TIMEOUT);
		}else if(choice[0] == 'p'){
			if(choice[1] == 's') disp_smi();
			if(choice[1] == 'd') disp_dma();
		}else if(choice[0] == 'r') goto start;
		else if(choice[0] == 'q') freeAtEnd();
		else if(choice[0] == 'h'){
			printf("r -> restart\r\n");
			printf("d -> dma write\r\n");
			printf("\t s -> smi\r\n");
			printf("\t c -> char\r\n");
			printf("s -> block smi write\r\n");
			printf("ps -> print smi registers\r\n");
			printf("q -> quit\r\n");
		}else printf("wrong choice\r\n");
	}

	// pas atteignable normalement
	freeAtEnd();
	return EXIT_FAILURE;
}

// Get virtual memory segment for peripheral regs or physical mem
void *map_segment(void* addr, uint32_t size){
    int fd;
    void *mem;

	fd = open("/dev/mem", O_RDWR|O_SYNC|O_CLOEXEC);
    if (fd < 0){
		printf("Error: can't open /dev/mem, run using sudo\n");
		exit(-1);
	}

    mem = (uint32_t*) mmap(0, PAGE_SIZE, PROT_WRITE|PROT_READ, MAP_SHARED, fd, (uint32_t)addr);
	if(mem == MAP_FAILED){
		printf("mmap Failed");
		exit(-1);
	}
    close(fd);
    return(mem);
}

void unmap_segment(void* addr, uint32_t size){
	uint8_t mem = munmap(addr, size);
	if(0 != mem){
		printf("munmap Failed");
		exit(-1);
	}
}
