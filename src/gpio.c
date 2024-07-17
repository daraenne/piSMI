#include "gpio.h"

extern uint32_t periph_addr;
volatile uint32_t *virt_gpio_regs;

int init_gpio(void){
	printf("addr gpio = %x\r\n",periph_addr + GPIO_BASE);
	virt_gpio_regs = (uint32_t*) map_segment((void *) (periph_addr + GPIO_BASE), PAGE_SIZE);
	if(!virt_gpio_regs){
		printf("erreur lors de map_segment pour GPIO\r\n");
		return 0;
	}

	return 1;
}

uint8_t config_gpio(uint8_t gpio, gpio_func_t func){
	INP_GPIO(gpio);
	switch(func){
		case IN: 	break;
		case OUT: 	OUT_GPIO(gpio); break;
		default:	SET_GPIO_ALT(gpio, func);
	}
}

uint8_t gpio_freeAll(void){
	unmap_segment(virt_gpio_regs, PAGE_SIZE);
	return 1;
}