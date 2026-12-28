#include "../inc/piSMI.h"

static struct file_operations fops = {
	.owner = THIS_MODULE,
	.open = Dopen,
	.release = Dclose,
	.read = Dread,
	.write = Dwrite,
	.unlocked_ioctl = Dioctl,
};

/* /dev file */
static dev_t devNr;
static struct class *devClass;
static struct cdev devFile;

/* ioctl et irq */
static struct task_struct *task = NULL;

/* un seul transfert a la fois */
static DEFINE_MUTEX(smi_lock);

/* Adresse de SMI_D donnee a dmaengine : physique (0xFE60000C) pour le noyau Raspberry Pi,
 * bus (0x7E60000C) pour le noyau standard. Avec la mauvaise, le DMA ecrirait en RAM. */
static unsigned long smi_dma_addr = PERIPH_BASE + SMI_BASE + SMI_DATA_REG;
module_param(smi_dma_addr, ulong, 0444);
MODULE_PARM_DESC(smi_dma_addr, "adresse de SMI_D pour dmaengine (0x7E60000C avec un noyau standard)");


static ssize_t Dread(struct file *f, char __user *user_buffer, size_t count, loff_t *offs){
	static const char msg[] = "test de copie\n";

	return simple_read_from_buffer(user_buffer, count, offs, msg, sizeof(msg) - 1);
}

static ssize_t Dwrite(struct file *f, const char __user *user_buffer, size_t count, loff_t *offs){
	size_t nb = min_t(size_t, count, WRITE_MAX);	// ecriture partielle au dela, comme le permet write()
	uint8_t *octets;
	uint16_t *tab;
	ssize_t ret = nb;

	if(!nb) return 0;
	octets = kmalloc(nb, GFP_KERNEL);
	tab = kmalloc(nb * sizeof(*tab), GFP_KERNEL);
	if(!octets || !tab){
		ret = -ENOMEM;
		goto fin;
	}
	if(copy_from_user(octets, user_buffer, nb)){
		ret = -EFAULT;
		goto fin;
	}
	for(size_t i=0; i<nb; i++) tab[i] = octets[i];		// un octet utilisateur = un mot de 16 bits
	mutex_lock(&smi_lock);
	if(!smi_dma_write(0, nb * sizeof(*tab), tab, 2, 0, 20)) ret = -EIO;
	mutex_unlock(&smi_lock);
fin:
	kfree(tab);
	kfree(octets);
	return ret;
}

static int Dopen(struct inode *df, struct file *inst){
	printk("file opened!\r\n");
	return 0;
}

static int Dclose(struct inode *df, struct file *inst){
	printk("file closed!\r\n");
	return 0;
}

static long int Dioctl(struct file *file, unsigned cmd, unsigned long arg) {
	if(cmd == REGISTER_UAPP) {
		task = get_current();
		printk("gpio_irq_signal: Userspace app with PID %d is registered\n", task->pid);
	}
	return 0;
}

static irqreturn_t __maybe_unused gpio_irq_handler(int irq, void *dev_id){
	struct siginfo info;
	printk("gpio_irq_signal: Interrupt was triggered and ISR was called!\n");

	if(task != NULL) {
		memset(&info, 0, sizeof(info));
		info.si_signo = SIGNR;
		info.si_code = SI_QUEUE;

		if(send_sig_info(SIGNR, (struct kernel_siginfo *) &info, task) < 0) printk("gpio_irq_signal: Error sending signal\n");
	}
	return IRQ_HANDLED;
}

static int __init Dinit(void) {
	struct device *dev;
	int ret;

	printk(KERN_NOTICE "Init du module pour le fonctionnement du SMI\r\n");
	
	printk(KERN_NOTICE "Creation du dev file\r\n");
	ret = alloc_chrdev_region(&devNr, 0, 1, DRIVER_NAME);
	if(ret < 0){
		printk(KERN_ERR "Erreur : impossible d'allouer le Dev Nr\r\n");
		goto devNrError;
	}
	printk(KERN_INFO "read_write dev_nr : %d.%d\r\n", devNr >> 20, devNr & 0xfffff);
	devClass = class_create(DRIVER_CLASS);
	if(IS_ERR(devClass)){
		ret = PTR_ERR(devClass);
		printk(KERN_ERR "Erreur : impossible de créer la classe\r\n");
		goto classError;
	}
	dev = device_create(devClass, NULL, devNr, NULL, DRIVER_NAME);
	if(IS_ERR(dev)){
		ret = PTR_ERR(dev);
		printk(KERN_ERR "Erreur : impossible de créer le fichier dans /dev/\r\n");
		goto fileError;
	}
	cdev_init(&devFile, &fops);
	ret = cdev_add(&devFile, devNr, 1);
	if(ret < 0){
		printk(KERN_ERR "Erreur : impossible d'enregistrer le module au kernel\r\n");
		goto addError;
	}
	printk(KERN_NOTICE "module enregistrer et lancer correctement, lancement des initialisations périphériques\r\n");
	ret = -ENOMEM;
	if(!gpio_init()){
		printk(KERN_ERR "Erreur : impossible de récupérer les registres GPIO\r\n");
		goto gpioIniterror;
	}
	printk(KERN_NOTICE "Initialisation des gpio OK\r\n");
	if(!dma_init(smi_dma_addr)){
		printk(KERN_ERR "Erreur : impossible d'obtenir un canal DMA\r\n");
		goto dmaInitError;
	}
	printk(KERN_NOTICE "Initialisation des DMA OK\r\n");
	if(!smi_init()){
		printk(KERN_ERR "Erreur : impossible de récupérer les registres SMI et d'allouer les buffer pour DMA\r\n");
		goto smiInitError;
	}
	if(!smi_setup()){
		printk(KERN_ERR "Erreur : impossible de setup le SMI\r\n");
		goto smiInitError;
	}
	// printk(KERN_NOTICE "Initialisation et setup du SMI OK\r\n");
	// if(gpio_request(BUTTON, "bouton")) {
	// 	printk("Error!\nCan not allocate bouton (gpio %d)\n", BUTTON - GPIO_DYNAMIC_BASE);
	// 	goto addError;
	// }
	// if(gpio_direction_input(BUTTON)) {
	// 	printk("Error!\nCan not set bouton to input!\n");
	// 	goto gpioDirError;
	// }
	// irq_number = gpio_to_irq(BUTTON);
	// if(request_irq(irq_number, (irq_handler_t) gpio_irq_handler, IRQF_TRIGGER_RISING, "my_gpio_irq_signal", NULL) != 0){
	// 	printk("Error!\nCan not request interrupt nr.: %d\n", irq_number);
	// 	goto gpioDirError;
	// }
	// printk("button is mapped to IRQ Nr.: %d\n", irq_number);
	return 0;
smiInitError:
	smi_freeAll();
dmaInitError:
	dma_freeAll();
gpioIniterror:
	gpio_freeAll();
	cdev_del(&devFile);
addError:
	device_destroy(devClass, devNr);
fileError:
	class_destroy(devClass);
classError:
	unregister_chrdev_region(devNr, 1);
devNrError:
	return ret;
}

static void __exit Dexit(void){
	smi_freeAll();
	dma_freeAll();
	gpio_freeAll();
	cdev_del(&devFile);
	device_destroy(devClass, devNr);
	class_destroy(devClass);
	unregister_chrdev_region(devNr, 1);
	printk(KERN_NOTICE "goodbye, kernel!\r\n");
}