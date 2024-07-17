#include "gpio.h"
#include "smi.h"
#include "main.h"
#include "dma.h"

#define setupPeriphs(func) if(!func()){ printf(#func " failed\r\n"); return EXIT_FAILURE; }	// macro pour l'initialisation des peripheriques

uint32_t periph_addr;

void freeAtEnd(void){
	// free allocated memory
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

	set_smi_timing(0, 0, 10, 10, 10, 10);

	// test dma
	while(1){
		config_gpio(7, OUT);
		#define testSize 10
		uint8_t _test[testSize] = "test";
		DMAMemHandle_t* test = dma_malloc(testSize * sizeof(uint8_t));
		DMAMemHandle_t* testres = dma_malloc(testSize * sizeof(uint8_t));
		memcpy(test->virtual_addr, _test, testSize);
		printf("test->virtual = %s\r\n", (uint8_t*)test->virtual_addr);
		dma_setup_cb((uint32_t *) test->bus_addr, (uint32_t *) testres->bus_addr, testSize, 1, 0, 1);
		start_dma(1);
		sleep(1);
		printf("testres->virtual = %s\r\n", (uint8_t*)testres->virtual_addr);
	}


	// while(1){
	// 	smi_block_write(0, NB_COUNTER, count, 0x5, 50000);
	// 	// sleep(1);
	// }

	while(1){
		printf("r -> restart\r\n");
		printf("d -> dma write\r\n");
		printf("b -> block write\r\n");
		printf("S -> print smi registers\r\n");
		printf("q -> quit\r\n");
		switch(getchar()){
			case 'd': 
				while(getchar() != '\n');
				smi_dma_write(0, NB_COUNTER, count, 0x5, 1, 32);
				break;
			case 'b':
				while(getchar() != '\n');
				smi_block_write(0, NB_COUNTER, count, 0x5, 500);
				break;
			case 'S':
				while(getchar() != '\n');
				disp_smi();
				break;
			case 'r': while(getchar() != '\n'); goto start;
			case 'q': freeAtEnd();
			case '\n': break;
			default: while(getchar() != '\n'); break;
		}
	}

	return EXIT_FAILURE;	// pas atteignable normalement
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

    mem = (uint32_t*) mmap(0, size, PROT_WRITE|PROT_READ, MAP_SHARED, fd, (uint32_t)addr);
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
