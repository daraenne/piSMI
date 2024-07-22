/*
Original:
https://github.com/raspberrypi/userland/blob/master/host_applications/linux/apps/hello_pi/hello_fft/mailbox.c
*/
#include "mailbox.h"
// #define DEBUG

static int mbox_property(int file_desc, void *buf){
	int ret_val = ioctl(file_desc, IOCTL_MBOX_PROPERTY, buf);
	if (ret_val < 0) printf("ioctl_set_msg failed:%d\n", ret_val);

	#if __DEBUG >= 2
		uint32_t *p = buf, size = *(uint32_t *)buf;
		for(uint8_t i=0; i<size/4; i++) printf("%04x: 0x%08x\n", i*sizeof *p, p[i]);
	#endif
  	return ret_val;
}

unsigned mem_alloc(int file_desc, unsigned size, unsigned align, unsigned flags){
	uint32_t p[9];

	// header
	p[0] = 9 * sizeof(*p);	// size
	p[1] = PROCESS_REQUEST;	// process request

	// tag
	p[2] = MEM_ALLOCATE; 	// (the tag id)
	p[3] = 12; 				// (size of the buffer)
	p[4] = 4; 				// (size of the response)
	p[5] = size; 			// (num bytes? or pages?)
	p[6] = align; 			// (alignment)
	p[7] = flags; 			// (MEM_FLAG_L1_NONALLOCATING)

	// end
	p[8] = END_TAG; 		// end tag

	#if __DEBUG >= 2
		printf("mem_alloc : \r\n");
		for(uint8_t i=0; i<p[0]/4; i++) printf("%04x: 0x%08x\n", i*sizeof *p, p[i]);
	#endif
	mbox_property(file_desc, p);
	return p[5];
}

unsigned mem_free(int file_desc, unsigned handle){
	unsigned p[7];

	// header
	p[0] = 7 * sizeof(*p); 	// size
	p[1] = PROCESS_REQUEST; // process request

	// request
	p[2] = MEM_FREE; 		// (the tag id)
	p[3] = 4; 				// (size of the buffer)
	p[4] = 4; 				// (size of the Response)
	p[5] = handle;

	//end
	p[6] = END_TAG; // end tag

	#if __DEBUG >= 2
		printf("mem_free : \r\n");
		for(uint8_t i=0; i<p[0]/4; i++) printf("%04x: 0x%08x\n", i*sizeof *p, p[i]);
	#endif
	mbox_property(file_desc, p);
	return p[5];
}

unsigned mem_lock(int file_desc, unsigned handle){
	uint32_t p[7];

	// header
	p[0] = 7 * sizeof(*p); 	// size
	p[1] = PROCESS_REQUEST;	// process request

	// request
	p[2] = MEM_LOCK; 		// (the tag id)
	p[3] = 4; 				// (size of the buffer)
	p[4] = 4; 				// (size of the Response)
	p[5] = handle;

	//end
	p[6] = END_TAG; 		// end tag

	#if __DEBUG >= 2
		printf("mem_lock : \r\n");
		for(uint8_t i=0; i<p[0]/4; i++) printf("%04x: 0x%08x\n", i*sizeof *p, p[i]);
	#endif
	mbox_property(file_desc, p);
	return p[5];
}

unsigned mem_unlock(int file_desc, unsigned handle){
	uint32_t p[7];

	// header
	p[0] = 7 * sizeof(*p);	// size
	p[1] = PROCESS_REQUEST; // process request

	// request
	p[2] = MEM_UNLOCK; 		// (the tag id)
	p[3] = 4; 				// (size of the buffer)
	p[4] = 4; 				// (size of the Response)
	p[5] = handle;

	//end
	p[6] = END_TAG; 		// end tag

	#if __DEBUG >= 2
		printf("mem_unlock : \r\n");
		for(uint8_t i=0; i<p[0]/4; i++) printf("%04x: 0x%08x\n", i*sizeof *p, p[i]);
	#endif
	mbox_property(file_desc, p);
	return p[5];
}

int mbox_open(void) {
   int file_desc;

   // open a char device file used for communicating with kernel mbox driver
   file_desc = open(DEVICE_FILE_NAME, 0);
   if (file_desc < 0) {
      printf("Can't open device file: %s\n", DEVICE_FILE_NAME);
      printf("Try creating a device file with: sudo mknod %s c %d 0\n", DEVICE_FILE_NAME, MAJOR_NUM);
      exit(-1);
   }
   return file_desc;
}

void mbox_close(int file_desc) { close(file_desc); }

