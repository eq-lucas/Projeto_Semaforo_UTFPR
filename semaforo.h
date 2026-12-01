/*
 * Projeto: Controlador de semáforo virtual - BCC5002 - UTFPR Campo Mourão.
 * Integrantes: Lucas Ferreira Dias (a2534185), Raul Baggio da Costa (a2707365)
 * e Luis Henrique Farias dos Santos (a2722771).
 * Definições compartilhadas entre o driver e a aplicação cliente.
 */
/* Evita incluir as mesmas definições mais de uma vez. */
#ifndef SEMAFORO_IOCTL_H
#define SEMAFORO_IOCTL_H

#include <linux/ioctl.h>
#include <linux/types.h>

/* Identificador dos ioctl e limites de duração dos sinais, em ms. */
#define MAGIC_NUM 'S'
#define TEMPO_MIN_MS 200U
#define TEMPO_MAX_MS 60000U

/* Valores usados para representar as três cores. */
enum estado_semaforo {
    SINAL_VERMELHO = 0,
    SINAL_VERDE = 1,
    SINAL_AMARELO = 2
};

/* Valores aceitos pelo comando de controle do ciclo. */
enum cmd_ciclo {
    CICLO_PAUSAR = 0,
    CICLO_INICIAR = 1,
    CICLO_REINICIAR = 2
};

/* Formato compartilhado entre o módulo e aplicações de 32 ou 64 bits. */
struct semaforo_tempos {
    __u32 verde_ms;
    __u32 amarelo_ms;
    __u32 vermelho_ms;
};

/* _IOW envia dados ao driver e _IOR retorna dados à aplicação. */
#define IOCTL_SET_TEMPOS   _IOW(MAGIC_NUM, 1, struct semaforo_tempos)
#define IOCTL_GET_ESTADO   _IOR(MAGIC_NUM, 2, __s32)
#define IOCTL_CTRL_CICLO   _IOW(MAGIC_NUM, 3, __s32)
#define IOCTL_GET_MUDANCAS _IOR(MAGIC_NUM, 4, __u64)

#endif
