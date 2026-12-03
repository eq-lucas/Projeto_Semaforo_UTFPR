/*
 * Projeto: Controlador de semáforo virtual - BCC5002 - UTFPR Campo Mourão.
 * Integrantes: Lucas Ferreira Dias (a2534185), Raul Baggio da Costa (a2707365)
 * e Luis Henrique Farias dos Santos (a2722771).
 * Driver de caracteres e controle periódico do dispositivo no kernel.
 */
#include <linux/cdev.h>
#include <linux/compat.h>
#include <linux/ctype.h>
#include <linux/device.h>
#include <linux/fs.h>
#include <linux/jiffies.h>
#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/proc_fs.h>
#include <linux/seq_file.h>
#include <linux/spinlock.h>
#include <linux/string.h>
#include <linux/timekeeping.h>
#include <linux/timer.h>
#include <linux/uaccess.h>
#include <linux/version.h>
#include "semaforo.h"

/* Nomes usados no registro das interfaces /dev, /proc e da classe. */
#define DEVICE_NAME "semaforo_virtual"
#define CLASS_NAME  "semaforo_class"

MODULE_LICENSE("GPL");
MODULE_AUTHOR("Lucas Ferreira Dias, Raul Baggio da Costa e Luis Henrique Farias dos Santos");
MODULE_DESCRIPTION("Driver de caracteres de um semaforo virtual");
MODULE_VERSION("3.0");

/* Configuração, estado e contadores compartilhados pelas operações. */
struct estado_publico {
	struct semaforo_tempos tempos;
	enum estado_semaforo cor;
	bool ativo;
	u64 mudancas, aberturas, fechamentos, leituras, escritas, ioctls;
};

/* Recursos internos: lock, temporizador, prazo e instante da carga. */
struct hardware_semaforo {
	struct estado_publico dados;
	spinlock_t lock;
	struct timer_list timer;
	unsigned long prazo;
	u64 inicio_seg;
};

/* Instância única do dispositivo e identificadores necessários ao registro. */
static struct hardware_semaforo hw;
static dev_t dev_num;
static struct cdev semaforo_cdev;
static struct class *semaforo_class;
static struct proc_dir_entry *proc_entry;

/* Converte a cor armazenada em um nome para as interfaces textuais. */
static const char *nome_estado(enum estado_semaforo cor)
{
	switch (cor) {
	case SINAL_VERDE: 
		return "VERDE";
	case SINAL_AMARELO: 
		return "AMARELO";
	default: 
		return "VERMELHO";
	}
}

/* Agenda a próxima transição conforme a duração da cor atual.
 * Deve ser chamada com o lock adquirido ou antes da publicação do dispositivo.
 */
static void agendar_cor(struct hardware_semaforo *dev)
{
	const struct semaforo_tempos *t = &dev->dados.tempos;
	unsigned int ms;

	switch (dev->dados.cor) {
	case SINAL_VERDE: 
		ms = t->verde_ms; 
		break;
	case SINAL_AMARELO: 
		ms = t->amarelo_ms; 
		break;
	default: 
		ms = t->vermelho_ms; 
		break;
	}

	/* Converte milissegundos em ticks e arma o timer para o prazo calculado. */
	dev->prazo = jiffies + msecs_to_jiffies(ms);
	mod_timer(&dev->timer, dev->prazo);
}

/* Callback do timer: avança a máquina de estados sem depender da aplicação. */
static void semaforo_timer_callback(struct timer_list *timer)
{
	struct hardware_semaforo *dev = container_of(timer, struct hardware_semaforo, timer);
	unsigned long flags;

	spin_lock_irqsave(&dev->lock, flags);

	/* Verifica o prazo vigente para impedir que uma expiração antiga antecipe a transição. */
	if (dev->dados.ativo && time_after_eq(jiffies, dev->prazo)) {
		switch (dev->dados.cor) {
		case SINAL_VERMELHO: 
			dev->dados.cor = SINAL_VERDE; 
			break;
		case SINAL_VERDE: 
			dev->dados.cor = SINAL_AMARELO; 
			break;
		case SINAL_AMARELO: 
			dev->dados.cor = SINAL_VERMELHO; 
			break;
		}
		dev->dados.mudancas++;
		agendar_cor(dev);
	}
	spin_unlock_irqrestore(&dev->lock, flags);
}

/* Altera o ciclo com hw.lock já adquirido pelo chamador. */
static void aplicar_controle_locked(enum cmd_ciclo cmd)
{
	switch (cmd) {

	/* A pausa preserva a cor e o contador; o callback não avança se inativo. */
	case CICLO_PAUSAR:
		hw.dados.ativo = false;
		break;

	/* Retoma a cor atual com um novo período completo, apenas se pausado. */
	case CICLO_INICIAR:
		if (!hw.dados.ativo) {
			hw.dados.ativo = true;
			agendar_cor(&hw);
		}
		break;

	/* Reinicia no vermelho e zera o contador de transições. */
	case CICLO_REINICIAR:
		hw.dados.cor = SINAL_VERMELHO;
		hw.dados.mudancas = 0;
		hw.dados.ativo = true;
		agendar_cor(&hw);
		break;
	}
}

/* Verifica os limites inclusivos de duração definidos no cabeçalho. */
static bool tempo_valido(u32 ms)
{
	return ms >= TEMPO_MIN_MS && ms <= TEMPO_MAX_MS;
}

/* Valida os três tempos antes de atualizar a configuração de uma só vez. */
static int configurar_tempos(const struct semaforo_tempos *t)
{
	unsigned long flags;

	if (!tempo_valido(t->verde_ms) || !tempo_valido(t->amarelo_ms) ||
	    !tempo_valido(t->vermelho_ms))
		return -EINVAL;

	spin_lock_irqsave(&hw.lock, flags);
	/* O prazo vigente é preservado; os novos tempos valem no próximo agendamento. */
	hw.dados.tempos = *t;
	spin_unlock_irqrestore(&hw.lock, flags);
	return 0;
}

/* Obtém uma cópia consistente dos dados sem copiar o lock nem o timer. */
static struct estado_publico copiar_estado(void)
{
	unsigned long flags;
	struct estado_publico estado;

	spin_lock_irqsave(&hw.lock, flags);
	estado = hw.dados;
	spin_unlock_irqrestore(&hw.lock, flags);
	return estado;
}

/* Produz a resposta textual de /dev a partir da cópia do estado. */
static int dev_show(struct seq_file *m, void *v)
{
	struct estado_publico d = copiar_estado();

	seq_printf(m, "Estado: %s | Ciclo: %s | Mudancas: %llu\n",
		   nome_estado(d.cor), d.ativo ? "ATIVO" : "PAUSADO", d.mudancas);
	return 0;
}

/* Inicializa a sessão de leitura e contabiliza somente aberturas bem-sucedidas. */
static int dev_open(struct inode *inode, struct file *file)
{
	unsigned long flags;
	int ret = single_open(file, dev_show, NULL);

	if (!ret) {
		/* Leituras simultâneas de um descritor duplicado compartilham a posição. */
		file->f_mode |= FMODE_ATOMIC_POS;
		spin_lock_irqsave(&hw.lock, flags);
		hw.dados.aberturas++;
		spin_unlock_irqrestore(&hw.lock, flags);
	}
	return ret;
}

/* Contabiliza a liberação final da sessão e libera os recursos de single_open. */
static int dev_release(struct inode *inode, struct file *file)
{
	unsigned long flags;

	spin_lock_irqsave(&hw.lock, flags);
	hw.dados.fechamentos++;
	spin_unlock_irqrestore(&hw.lock, flags);
	return single_release(inode, file);
}

/* seq_read permite leituras parciais; só conta chamadas que retornam dados. */
static ssize_t dev_read(struct file *file, char __user *buf, size_t len, loff_t *pos)
{
	unsigned long flags;
	ssize_t ret = seq_read(file, buf, len, pos);

	if (ret > 0) {
		spin_lock_irqsave(&hw.lock, flags);
		hw.dados.leituras++;
		spin_unlock_irqrestore(&hw.lock, flags);
	}
	return ret;
}

/* Copia uma entrada do usuário para um buffer do kernel.
 * Rejeita tamanho inválido e nulos embutidos antes de terminar a string.
 */
static int copiar_texto(char *dest, size_t capacidade, const char __user *src, size_t n)
{
	if (!n || n >= capacidade) {
		return -EINVAL;
	}

	if (copy_from_user(dest, src, n)) {
		return -EFAULT;
	}

	if (memchr(dest, '\0', n)) {
		return -EINVAL;
	}

	dest[n] = '\0';
	return 0;
}

/* Interpreta os comandos textuais recebidos em /dev. */
static ssize_t dev_write(struct file *file, const char __user *buf, size_t len, loff_t *pos)
{
	char texto[32], *cmd;
	enum cmd_ciclo controle;
	unsigned long flags;
	int ret = copiar_texto(texto, sizeof(texto), buf, len);

	if (ret) {
		return ret;
	}

	/* Remove espaços das extremidades e aceita comandos sem distinguir maiúsculas. */
	cmd = strim(texto);
	if (!strcasecmp(cmd, "INICIAR")) {
		controle = CICLO_INICIAR;
	}
	else if (!strcasecmp(cmd, "PAUSAR")) {
		controle = CICLO_PAUSAR;
	}
	else if (!strcasecmp(cmd, "REINICIAR")) {
		controle = CICLO_REINICIAR;
	}
	else {
		return -EINVAL;
	}

	spin_lock_irqsave(&hw.lock, flags);
	aplicar_controle_locked(controle);
	hw.dados.escritas++;
	spin_unlock_irqrestore(&hw.lock, flags);
	return len;
}

/* Processa os comandos binários definidos no cabeçalho compartilhado. */
static long dev_ioctl(struct file *file, unsigned int cmd, unsigned long arg)
{
	void __user *p = (void __user *)arg;
	struct semaforo_tempos tempos;
	unsigned long flags;
	u64 mudancas;
	s32 valor;

	spin_lock_irqsave(&hw.lock, flags);
	/* Conta todas as tentativas, inclusive comandos rejeitados. */
	hw.dados.ioctls++;
	spin_unlock_irqrestore(&hw.lock, flags);

	switch (cmd) {
	/* Alterações exigem descritor com permissão de escrita. */
	case IOCTL_SET_TEMPOS:
		if (!(file->f_mode & FMODE_WRITE)) {
			return -EBADF;
		}

		if (copy_from_user(&tempos, p, sizeof(tempos))) {
			return -EFAULT;
		}

		return configurar_tempos(&tempos);

	/* Recebe e valida o identificador da operação antes de controlar o ciclo. */
	case IOCTL_CTRL_CICLO:
		if (!(file->f_mode & FMODE_WRITE)) {
			return -EBADF;
		}
		if (get_user(valor, (s32 __user *)p)) {
			return -EFAULT;
		}
		if (valor < CICLO_PAUSAR || valor > CICLO_REINICIAR) {
			return -EINVAL;
		}

		spin_lock_irqsave(&hw.lock, flags);
		aplicar_controle_locked(valor);
		spin_unlock_irqrestore(&hw.lock, flags);
		return 0;

	/* Consultas copiam os dados para o usuário fora da região crítica. */
	case IOCTL_GET_ESTADO:
		valor = copiar_estado().cor;
		return put_user(valor, (s32 __user *)p);

	case IOCTL_GET_MUDANCAS:
		mudancas = copiar_estado().mudancas;
		return copy_to_user(p, &mudancas, sizeof(mudancas)) ? -EFAULT : 0;

	default:
		return -ENOTTY;
	}
}

/* Associa as chamadas de arquivo aos métodos do driver. */
static const struct file_operations fops = {
	/* Impede a remoção normal do módulo enquanto houver referências abertas. */
	.owner = THIS_MODULE,
	.open = dev_open,
	.release = dev_release,
	.read = dev_read,
	.write = dev_write,
	/* Permite voltar ao início do arquivo para consultar novamente o estado. */
	.llseek = seq_lseek,
	.unlocked_ioctl = dev_ioctl,

#ifdef CONFIG_COMPAT
	/* Adapta os ponteiros ioctl de aplicações compatíveis de 32 bits. */
	.compat_ioctl = compat_ptr_ioctl,
#endif
};

/* Exibe a configuração e as estatísticas em /proc/semaforo_virtual. */
static int proc_show(struct seq_file *m, void *v)
{
	struct estado_publico d = copiar_estado();

	seq_puts(m, "=== Controlador de Semaforo Virtual ===\n");
	seq_printf(m, "Estado Atual        : %s (%d)\n", nome_estado(d.cor), d.cor);
	seq_printf(m, "Status do Ciclo     : %s\n", d.ativo ? "ATIVO" : "PAUSADO");
	seq_printf(m, "Verde               : %u ms\n", d.tempos.verde_ms);
	seq_printf(m, "Amarelo             : %u ms\n", d.tempos.amarelo_ms);
	seq_printf(m, "Vermelho            : %u ms\n", d.tempos.vermelho_ms);
	seq_printf(m, "Mudancas de Estado  : %llu\n", d.mudancas);
	seq_printf(m, "Tempo desde a carga : %llu s\n", ktime_get_boottime_seconds() - hw.inicio_seg);
	seq_printf(m, "Aberturas (/dev)    : %llu\n", d.aberturas);
	seq_printf(m, "Fechamentos (/dev)  : %llu\n", d.fechamentos);
	seq_printf(m, "Leituras com dados  : %llu\n", d.leituras);
	seq_printf(m, "Escritas aceitas    : %llu\n", d.escritas);
	seq_printf(m, "Tentativas ioctl()  : %llu\n", d.ioctls);
	return 0;
}

/* Prepara a leitura da interface /proc com seq_file. */
static int proc_open(struct inode *inode, struct file *file)
{
	return single_open(file, proc_show, NULL);
}

/* Três inteiros decimais, na ordem verde, amarelo e vermelho. */
static ssize_t proc_write(struct file *file, const char __user *buf, size_t len, loff_t *pos)
{
	char texto[64], *resto = texto, *palavra;
	u32 valores[3];
	unsigned int i = 0;
	struct semaforo_tempos tempos;
	int ret = copiar_texto(texto, sizeof(texto), buf, len);

	if (ret) {
		return ret;
	}

	/* Separa os valores por espaços e rejeita tokens extras ou inválidos. */
	while ((palavra = strsep(&resto, " \t\n\r\v\f")) != NULL) {
		if (!*palavra) {
			continue;
		}

		if (i == ARRAY_SIZE(valores) || !isdigit(*palavra) ||
		    kstrtou32(palavra, 10, &valores[i])) {
			return -EINVAL;
			}

		i++;
	}

	if (i != ARRAY_SIZE(valores)) {
		return -EINVAL;
	}

	tempos.verde_ms = valores[0];
	tempos.amarelo_ms = valores[1];
	tempos.vermelho_ms = valores[2];
	ret = configurar_tempos(&tempos);

	if (ret) {
		return ret;
	}

	return len;
}

/* Operações de consulta e configuração da entrada em procfs. */
static const struct proc_ops proc_fops = {
	.proc_open = proc_open,
	.proc_read = seq_read,
	.proc_write = proc_write,
	.proc_lseek = seq_lseek,
	.proc_release = single_release,
};

/* Desativa o ciclo e aguarda a conclusão de qualquer callback pendente. */
static void desligar_timer(void)
{
	unsigned long flags;

	spin_lock_irqsave(&hw.lock, flags);
	hw.dados.ativo = false;
	spin_unlock_irqrestore(&hw.lock, flags);
	/* A espera ocorre fora do lock usado pelo callback. */
/* Usa a operação de desligamento disponível na versão do kernel. */
#if LINUX_VERSION_CODE >= KERNEL_VERSION(6, 2, 0)
	timer_shutdown_sync(&hw.timer);
#else
	del_timer_sync(&hw.timer);
#endif
}

/* Inicializa o módulo e registra as interfaces do dispositivo. */
static int __init semaforo_init(void)
{
	struct device *dispositivo;
	int ret;

	/* Reserva dinamicamente um número de dispositivo de caracteres. */
	ret = alloc_chrdev_region(&dev_num, 0, 1, DEVICE_NAME);
	if (ret) {
		return ret;
	}

/* A assinatura de class_create depende da versão do kernel. */
#if LINUX_VERSION_CODE >= KERNEL_VERSION(6, 4, 0) 
	semaforo_class = class_create(CLASS_NAME);
#else
	semaforo_class = class_create(THIS_MODULE, CLASS_NAME);
#endif
	if (IS_ERR(semaforo_class)) {
		ret = PTR_ERR(semaforo_class);
		goto liberar_numero;
	}

	/* Inicializa estado e timer antes de tornar as interfaces acessíveis. */
	spin_lock_init(&hw.lock);
	hw.dados.tempos = (struct semaforo_tempos){5000, 2000, 5000};
	hw.dados.cor = SINAL_VERMELHO;
	hw.dados.ativo = true;
	hw.inicio_seg = ktime_get_boottime_seconds();
	timer_setup(&hw.timer, semaforo_timer_callback, 0);
	agendar_cor(&hw);

	/* Permite consulta geral em /proc e escrita apenas pelo proprietário. */
	proc_entry = proc_create(DEVICE_NAME, 0644, NULL, &proc_fops);
	if (!proc_entry) {
		ret = -ENOMEM;
		goto parar_timer;
	}

	/* Registra as operações antes de publicar o arquivo em /dev. */
	cdev_init(&semaforo_cdev, &fops);
	semaforo_cdev.owner = THIS_MODULE;
	ret = cdev_add(&semaforo_cdev, dev_num, 1);

	if (ret) {
		goto remover_proc;
	}

	dispositivo = device_create(semaforo_class, NULL, dev_num, NULL, DEVICE_NAME);

	if (IS_ERR(dispositivo)) {
		ret = PTR_ERR(dispositivo);
		goto remover_cdev;
	}
	
	pr_info("semaforo: dispositivo pronto em /dev/%s\n", DEVICE_NAME);
	return 0;

/* Em caso de falha, desfaz apenas as etapas já concluídas. */
remover_cdev:
	cdev_del(&semaforo_cdev);
remover_proc:
	proc_remove(proc_entry);
parar_timer:
	desligar_timer();
	class_destroy(semaforo_class);
liberar_numero:
	unregister_chrdev_region(dev_num, 1);
	return ret;
}

/* Retira as interfaces, encerra o timer e libera os registros do driver. */
static void __exit semaforo_exit(void)
{
	device_destroy(semaforo_class, dev_num);
	cdev_del(&semaforo_cdev);
	proc_remove(proc_entry);
	desligar_timer();
	class_destroy(semaforo_class);
	unregister_chrdev_region(dev_num, 1);
	pr_info("semaforo: modulo removido\n");
}

/* Indica ao kernel as rotinas executadas na carga e na remoção. */
module_init(semaforo_init);
module_exit(semaforo_exit);
