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
	case SINAL_VERDE: return "VERDE";
	case SINAL_AMARELO: return "AMARELO";
	default: return "VERMELHO";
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
	case SINAL_VERDE: ms = t->verde_ms; break;
	case SINAL_AMARELO: ms = t->amarelo_ms; break;
	default: ms = t->vermelho_ms; break;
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
		case SINAL_VERMELHO: dev->dados.cor = SINAL_VERDE; break;
		case SINAL_VERDE: dev->dados.cor = SINAL_AMARELO; break;
		case SINAL_AMARELO: dev->dados.cor = SINAL_VERMELHO; break;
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

