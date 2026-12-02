/*
 * Projeto: Controlador de semáforo virtual - BCC5002 - UTFPR Campo Mourão.
 * Integrantes: Lucas Ferreira Dias (a2534185), Raul Baggio da Costa (a2707365)
 * e Luis Henrique Farias dos Santos (a2722771).
 * Cliente em espaço de usuário para consulta e controle do semáforo.
 */
#define _POSIX_C_SOURCE 200809L
#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <inttypes.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <unistd.h>
#include "semaforo.h"

/* Caminho do dispositivo e tamanho máximo do buffer de entrada do menu. */
#define DEVICE_PATH "/dev/semaforo_virtual"
#define LINHA 96

/* Apresenta os comandos disponíveis para execução no terminal. */
static void uso(void)
{
    puts("Uso: ./app [ler | estado | tempos V A R | iniciar | pausar | reiniciar | mudancas | escrever COMANDO]");
    puts("Sem argumentos, abre o menu. Tempos em milissegundos (200 a 60000).");
}

/* Consulta o estado textual do dispositivo e imprime todos os dados lidos. */
static int ler_estado(int fd)
{
    char buf[128];
    ssize_t n;

    /* Volta ao início para permitir consultas consecutivas no mesmo descritor. */
    if (lseek(fd, 0, SEEK_SET) < 0)
        return -1;
    while ((n = read(fd, buf, sizeof(buf))) != 0) {
        if (n < 0) {
            /* Repete a leitura caso tenha sido interrompida por um sinal. */
            if (errno == EINTR)
                continue;
            return -1;
        }
        if (fwrite(buf, 1, (size_t)n, stdout) != (size_t)n)
            return -1;
    }
    return 0;
}

/* Converte uma entrada decimal em inteiro de 32 bits sem sinal. */
static int obter_tempo(const char *texto, __u32 *valor)
{
    char *fim;
    unsigned long ms;

    if (!isdigit((unsigned char)texto[0]))
        return 0;
    errno = 0;
    ms = strtoul(texto, &fim, 10);
    /* O driver valida os limites operacionais; aqui validamos o formato. */
    if (errno || *fim || ms > UINT32_MAX)
        return 0;
    *valor = (__u32)ms;
    return 1;
}

/* Executa um comando, compartilhando a lógica entre menu e terminal. */
static int executar(int fd, int argc, char *const args[])
{
    const char *cmd = args[0];
    struct semaforo_tempos tempos;
    __s32 estado, controle;
    __u64 mudancas;
    ssize_t n;
    size_t len;

    if (argc == 1 && !strcmp(cmd, "ler"))
        return ler_estado(fd);
    /* Consulta a cor por ioctl e valida o índice antes de exibir o nome. */
    if (argc == 1 && !strcmp(cmd, "estado")) {
        static const char *const nomes[] = {"VERMELHO", "VERDE", "AMARELO"};

        if (ioctl(fd, IOCTL_GET_ESTADO, &estado) < 0)
            return -1;
        if (estado < SINAL_VERMELHO || estado > SINAL_AMARELO) {
            errno = EPROTO;
            return -1;
        }
        puts(nomes[estado]);
        return 0;
    }
    /* Consulta o contador de transições automáticas. */
    if (argc == 1 && !strcmp(cmd, "mudancas")) {
        if (ioctl(fd, IOCTL_GET_MUDANCAS, &mudancas) < 0)
            return -1;
        printf("%" PRIu64 "\n", (uint64_t)mudancas);
        return 0;
    }
    /* Envia os três tempos juntos ao driver para validação e configuração. */
    if (argc == 4 && !strcmp(cmd, "tempos")) {
        if (!obter_tempo(args[1], &tempos.verde_ms) ||
            !obter_tempo(args[2], &tempos.amarelo_ms) ||
            !obter_tempo(args[3], &tempos.vermelho_ms)) {
            fputs("Informe três inteiros não negativos representáveis em 32 bits.\n", stderr);
            errno = EINVAL;
            return -1;
        }
        if (ioctl(fd, IOCTL_SET_TEMPOS, &tempos) < 0)
            return -1;
        puts("Tempos configurados.");
        return 0;
    }
    /* Envia um comando textual e verifica se todos os bytes foram aceitos. */
    if (argc == 2 && !strcmp(cmd, "escrever")) {
        len = strlen(args[1]);
        n = write(fd, args[1], len);
        if (n < 0)
            return -1;
        if ((size_t)n != len || !n) {
            errno = EIO;
            return -1;
        }
        puts("Comando textual aplicado.");
        return 0;
    }
    /* Converte os comandos de controle no valor esperado pelo ioctl. */
    if (argc == 1 && !strcmp(cmd, "iniciar"))
        controle = CICLO_INICIAR;
    else if (argc == 1 && !strcmp(cmd, "pausar"))
        controle = CICLO_PAUSAR;
    else if (argc == 1 && !strcmp(cmd, "reiniciar"))
        controle = CICLO_REINICIAR;
    else {
        uso();
        errno = EINVAL;
        return -1;
    }
    if (ioctl(fd, IOCTL_CTRL_CICLO, &controle) < 0)
        return -1;
    printf("Controle aplicado: %s.\n", cmd);
    return 0;
}

/* 0 indica fim da entrada, -1 uma linha rejeitada e 1 uma resposta completa. */
static int ler_linha(const char *pergunta, char out[LINHA])
{
    char *fim, *inicio;
    int ch;

    fputs(pergunta, stdout);
    fflush(stdout);
    if (!fgets(out, LINHA, stdin))
        return 0;
    /* Descarta o restante de uma linha que excede o tamanho do buffer. */
    if (!strchr(out, '\n') && !feof(stdin)) {
        while ((ch = getchar()) != '\n' && ch != EOF) { }
        fputs("Linha longa demais. Tente novamente.\n", stderr);
        return -1;
    }
    /* Remove espaços e quebras de linha das extremidades da entrada. */
    inicio = out;
    while (isspace((unsigned char)*inicio))
        inicio++;
    fim = inicio + strlen(inicio);
    while (fim > inicio && isspace((unsigned char)fim[-1]))
        fim--;
    memmove(out, inicio, (size_t)(fim - inicio));
    out[fim - inicio] = '\0';
    return 1;
}

/* Exibe o menu e solicita somente os argumentos da opção selecionada. */
static int menu(int fd)
{
    static char *const comandos[] = {
        NULL, "ler", "estado", "tempos", "iniciar", "pausar", "reiniciar", "mudancas", "escrever"
    };
    static const char *const perguntas[] = {
        "Verde (ms): ", "Amarelo (ms): ", "Vermelho (ms): "
    };
    char opcao[LINHA], entradas[3][LINHA], *args[4];
    int n, i, resposta;

    for (;;) {
        puts("\n1. Ler estado completo (/dev)      2. Consultar cor (ioctl)");
        puts("3. Configurar durações (ioctl)     4. Iniciar ciclo (ioctl)");
        puts("5. Pausar ciclo (ioctl)            6. Reiniciar ciclo (ioctl)");
        puts("7. Consultar mudanças (ioctl)      8. Enviar comando textual (/dev)");
        puts("0. Sair");
        resposta = ler_linha("Opção: ", opcao);
        if (!resposta || (resposta == 1 && !strcmp(opcao, "0")))
            return ferror(stdin) ? EXIT_FAILURE : EXIT_SUCCESS;
        if (resposta < 0)
            continue;
        if (strlen(opcao) != 1 || opcao[0] < '1' || opcao[0] > '8') {
            fputs("Opção inválida.\n", stderr);
            continue;
        }
        /* Monta os argumentos no mesmo formato dos comandos de terminal. */
        args[0] = comandos[opcao[0] - '0'];
        n = opcao[0] == '3' ? 3 : (opcao[0] == '8' ? 1 : 0);
        for (i = 0; i < n; i++) {
            const char *p = opcao[0] == '8' ? "INICIAR, PAUSAR ou REINICIAR: " : perguntas[i];
            resposta = ler_linha(p, entradas[i]);
            if (!resposta)
                return ferror(stdin) ? EXIT_FAILURE : EXIT_SUCCESS;
            if (resposta < 0)
                break;
            args[i + 1] = entradas[i];
        }
        if (i == n && executar(fd, n + 1, args) < 0)
            perror("Semáforo");
    }
}

/* Abre o dispositivo, executa a operação solicitada e fecha o descritor. */
int main(int argc, char *argv[])
{
    int fd, status = EXIT_SUCCESS;
    int modo = O_RDWR;

    if (argc == 2 && (!strcmp(argv[1], "--help") || !strcmp(argv[1], "-h"))) {
        uso();
        return EXIT_SUCCESS;
    }
    /* Consultas diretas não necessitam de permissão de escrita. */
    if (argc == 2 && (!strcmp(argv[1], "ler") || !strcmp(argv[1], "estado") ||
                      !strcmp(argv[1], "mudancas")))
        modo = O_RDONLY;
    fd = open(DEVICE_PATH, modo);
    if (fd < 0) {
        perror(DEVICE_PATH);
        return EXIT_FAILURE;
    }
    /* Sem argumentos, mantém o descritor aberto durante o menu interativo. */
    if (argc == 1)
        status = menu(fd);
    else if (executar(fd, argc - 1, argv + 1) < 0) {
        perror("Semáforo");
        status = EXIT_FAILURE;
    }
    if (close(fd) < 0) {
        perror("close");
        status = EXIT_FAILURE;
    }
    return status;
}
