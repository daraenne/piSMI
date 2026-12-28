#include "../inc/dma.h"

/* Transferts memoire -> peripherique par dmaengine : c'est Linux qui attribue le canal,
 * programme les blocs de controle et signale la fin du transfert. */
static struct dma_chan *chan;
static DECLARE_COMPLETION(dma_done);
static uint8_t dma_busy;		// protege par le verrou de Dwrite

static void dma_callback(void *param){
	complete(&dma_done);
}

// dst : adresse du registre de donnees, au format attendu par le pilote DMA du noyau
uint8_t dma_init(phys_addr_t dst){
	struct dma_slave_config config = {
		.direction = DMA_MEM_TO_DEV,
		.dst_addr = dst,
		.dst_addr_width = DMA_SLAVE_BUSWIDTH_4_BYTES,
	};
	struct device_node *node = of_find_compatible_node(NULL, NULL, DMA_OF_COMPAT);

	if(!node){
		printk(KERN_ERR "Erreur : noeud " DMA_OF_COMPAT " absent du device tree\r\n");
		return 0;
	}
	chan = of_dma_request_slave_channel(node, DMA_OF_NAME);
	of_node_put(node);
	if(IS_ERR(chan)){
		printk(KERN_ERR "Erreur : Impossible de récuperer un channel dma (%ld)\r\n", PTR_ERR(chan));
		chan = NULL;
		return 0;
	}
	if(dmaengine_slave_config(chan, &config)){
		printk(KERN_ERR "Erreur : configuration du channel dma refusée\r\n");
		return 0;
	}
	return 1;
}

// attend la fin du transfert en cours ; l'arrete et retourne 0 si le delai est depasse
uint8_t dma_wait(uint32_t time_out_ms){
	if(!dma_busy) return 1;
	dma_busy = 0;
	if(wait_for_completion_timeout(&dma_done, msecs_to_jiffies(time_out_ms))) return 1;
	dmaengine_terminate_sync(chan);
	printk(KERN_ERR "Erreur : le transfert DMA ne se termine pas\r\n");
	return 0;
}

uint8_t dma_start(dma_addr_t src, uint32_t bytes){
	struct dma_async_tx_descriptor *desc;

	if(!dma_wait(DMA_TIMEOUT_MS)) return 0;

	desc = dmaengine_prep_slave_single(chan, src, bytes, DMA_MEM_TO_DEV, DMA_PREP_INTERRUPT | DMA_CTRL_ACK);
	if(!desc){
		printk(KERN_ERR "Erreur : préparation du transfert DMA\r\n");
		return 0;
	}
	desc->callback = dma_callback;
	reinit_completion(&dma_done);
	if(dma_submit_error(dmaengine_submit(desc))){
		printk(KERN_ERR "Erreur : envoi du transfert DMA\r\n");
		return 0;
	}
	dma_busy = 1;
	dma_async_issue_pending(chan);
	return 1;
}

DMAMemHandle_t* dma_malloc(unsigned int size){
    DMAMemHandle_t* mem = (DMAMemHandle_t *) kmalloc(sizeof(*mem), GFP_KERNEL);
	if(!mem){
		printk(KERN_ERR "Erreur : impossible d'allouer la mémoire pour le DMAMemHandele\r\n");
		return NULL;
	}
	mem->virtual_addr = dma_alloc_coherent(chan->device->dev, size, &(mem->bus_addr), GFP_KERNEL);
	if(!mem->virtual_addr){
		printk(KERN_ERR "Erreur : impossible d'allouer la mémoire unchached\r\n");
		kfree(mem);
		return NULL;
	}
    mem->size = size;

    return mem;
}

void dma_free(volatile DMAMemHandle_t* mem){
	if(!mem) return;
	dma_free_coherent(chan->device->dev, mem->size, (void *) mem->virtual_addr, mem->bus_addr);
	kfree((const void *) mem);
}

uint8_t dma_freeAll(void){
	if(chan){
		dmaengine_terminate_sync(chan);
		dma_release_channel(chan);
	}
	chan = NULL;
	dma_busy = 0;
	return 1;
}
