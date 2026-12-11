# Controlador de semáforo virtual

UTFPR – Campo Mourão | BCC5002 – Sistemas Operacionais

- Lucas Ferreira Dias – RA a2534185
- Raul Baggio da Costa – RA a2707365
- Luis Henrique Farias dos Santos – RA a2722771

Driver de dispositivo virtual desenvolvido em C para o kernel Linux. Simula um semáforo de trânsito com duração configurável dos sinais, controle do ciclo e estatísticas de utilização.

## Compilação e execução

Ambiente utilizado: Linux Mint 22.1, kernel `6.8.0-51-generic`. Recomenda-se utilizar uma máquina virtual Linux.

```bash
sudo apt install build-essential linux-headers-$(uname -r)
git clone https://github.com/eq-lucas/Projeto_Semaforo_UTFPR.git
cd Projeto_Semaforo_UTFPR
make
sudo insmod ./semaforo.ko
```

Abra o menu interativo:

```bash
sudo ./app
```

Consulte a ajuda da aplicação:

```bash
./app --help
```

## Funcionamento

O semáforo inicia em vermelho com o ciclo automático ativo.

```text
VERMELHO -> VERDE -> AMARELO -> VERMELHO -> ...
```

Tempos padrão: verde 5 s, amarelo 2 s e vermelho 5 s.

O estado é compartilhado entre todas as aplicações. Fechar o menu não interrompe o semáforo. O ciclo continua enquanto o módulo estiver carregado.

## Comandos

Execute os comandos abaixo no terminal, na pasta do projeto, com o módulo carregado.

### Consultar o dispositivo (read)

Exibe a cor atual, o status do ciclo e o número de mudanças.

```bash
sudo ./app ler
```

### Comandos ioctl

A aplicação executa os quatro comandos `ioctl` do driver por meio dos seguintes comandos de terminal.

**IOCTL_SET_TEMPOS — Configurar a duração dos sinais**

```bash
sudo ./app tempos 3000 1000 5000
```

Ordem: verde, amarelo e vermelho, em milissegundos. Cada valor deve estar entre 200 e 60000. Os novos tempos são usados nos próximos agendamentos do ciclo.

**IOCTL_GET_ESTADO — Consultar a cor atual**

```bash
sudo ./app estado
```

**IOCTL_CTRL_CICLO — Controlar o ciclo**

Pausar, mantendo a cor atual:

```bash
sudo ./app pausar
```

Retomar o ciclo a partir da cor atual:

```bash
sudo ./app iniciar
```

Reiniciar em vermelho, ativar o ciclo e zerar o contador de mudanças:

```bash
sudo ./app reiniciar
```

**IOCTL_GET_MUDANCAS — Consultar o número de mudanças de cor**

```bash
sudo ./app mudancas
```

As consultas e a configuração dos tempos funcionam tanto com o ciclo ativo quanto pausado. Não é possível selecionar diretamente a cor verde ou amarela.

### Enviar comandos de texto (write)

```bash
sudo ./app escrever PAUSAR
sudo ./app escrever INICIAR
sudo ./app escrever REINICIAR
```

### Exemplo de uso

```bash
# Configurar os tempos e reiniciar o ciclo
sudo ./app tempos 3000 1000 5000
sudo ./app reiniciar

# Pausar e consultar o estado
sudo ./app pausar
sudo ./app ler

# Retomar e acompanhar as mudanças de cor
sudo ./app iniciar
sudo watch -n 0.5 cat /dev/semaforo_virtual
```

Pressione `Ctrl+C` para sair do monitoramento.

## Interface /dev

Consultar e controlar o dispositivo sem utilizar a aplicação:

```bash
sudo cat /dev/semaforo_virtual
printf 'PAUSAR\n' | sudo tee /dev/semaforo_virtual
printf 'INICIAR\n' | sudo tee /dev/semaforo_virtual
printf 'REINICIAR\n' | sudo tee /dev/semaforo_virtual
```

## Interface /proc

Consultar o estado, os tempos e as estatísticas de utilização:

```bash
cat /proc/semaforo_virtual
```

Configurar os tempos (verde, amarelo e vermelho):

```bash
printf '1200 500 1500\n' | sudo tee /proc/semaforo_virtual
```

As estatísticas incluem mudanças de estado, tempo desde a carga, aberturas, fechamentos, leituras, escritas e chamadas ioctl. Reiniciar o ciclo zera apenas o contador de mudanças de cor.

## Testes

### Validação de parâmetros

Os comandos abaixo devem ser rejeitados:

```bash
sudo ./app tempos 100 400 1000
sudo ./app tempos 800 400 60001
sudo ./app escrever INVALIDO
printf '1000 500\n' | sudo tee /proc/semaforo_virtual
```

### Acessos concorrentes

```bash
sudo ./app tempos 800 400 1000 &
sudo ./app tempos 1200 500 1500 &
sudo ./app ler &
wait
cat /proc/semaforo_virtual
```

Os tempos resultantes devem corresponder integralmente a um dos dois conjuntos configurados.

## Remoção do módulo

Feche o menu e os demais clientes antes de executar:

```bash
sudo rmmod semaforo
make clean
```

## Arquivos

- [`semaforo.c`](semaforo.c): driver e temporizador do kernel.
- [`semaforo.h`](semaforo.h): constantes e comandos ioctl.
- [`app.c`](app.c): aplicação em espaço de usuário.
- [`Makefile`](Makefile): compilação do projeto.
- [`relatorio/`](relatorio/): relatório técnico.

## Requisitos do projeto

1. **Módulo carregável em C:** `semaforo_init()` e `semaforo_exit()`.
2. **Interface /proc:** `proc_create()`, `proc_show()` e `proc_write()`.
3. **Dispositivo em /dev:** `alloc_chrdev_region()`, `cdev_add()` e `device_create()`.
4. **Operações de arquivo:** `dev_open()`, `dev_release()`, `dev_read()` e `dev_write()`.
5. **Comandos ioctl:** quatro comandos implementados em `dev_ioctl()`.
6. **Aplicação em C:** `app.c`, com menu e comandos de terminal.
7. **Concorrência:** proteção dos dados compartilhados com `spin_lock_irqsave()` e `spin_unlock_irqrestore()`.
8. **Tratamento de erros:** validação dos tempos e comandos, com códigos de erro do kernel.
9. **Estatísticas:** contadores de utilização consultados por `proc_show()`.
10. **Liberação de recursos:** `semaforo_exit()` e tratamento de falhas na inicialização.
