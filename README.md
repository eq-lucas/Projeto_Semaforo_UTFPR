# Controlador de semáforo virtual

UTFPR – Campo Mourão | BCC5002 – Sistemas Operacionais

- Lucas Ferreira Dias – RA a2534185
- Raul Baggio da Costa – RA a2707365
- Luis Henrique Farias dos Santos – RA a2722771

Módulo carregável do kernel Linux, desenvolvido em C, que simula um semáforo de trânsito. O dispositivo permite consultar a cor atual, configurar a duração dos sinais, controlar o ciclo e acompanhar estatísticas de utilização.

## Compilação e execução

Recomenda-se utilizar uma máquina virtual Linux. Ambiente utilizado no projeto: Linux Mint 22.1, kernel `6.8.0-51-generic`.

Instale as dependências (Linux Mint ou Ubuntu):

```bash
sudo apt install build-essential linux-headers-$(uname -r)
```

Clone o repositório, compile e carregue o módulo:

```bash
git clone https://github.com/utfpr-projects-ldias/Projeto_Semaforo_UTFPR.git
cd Projeto_Semaforo_UTFPR
make
sudo insmod ./semaforo.ko
```

Verifique se o módulo e as interfaces estão disponíveis:

```bash
lsmod | grep '^semaforo '
ls -l /dev/semaforo_virtual /proc/semaforo_virtual
```

Execute a aplicação:

```bash
sudo ./app
```

Para consultar os comandos disponíveis sem abrir o dispositivo:

```bash
./app --help
```

## Funcionamento

Ao carregar o módulo, o semáforo inicia em vermelho, com o ciclo ativo. As transições são realizadas automaticamente por um temporizador no kernel:

```text
VERMELHO -> VERDE -> AMARELO -> VERMELHO -> ...
```

| Sinal | Duração padrão |
| --- | ---: |
| Verde | 5000 ms |
| Amarelo | 2000 ms |
| Vermelho | 5000 ms |

O dispositivo possui uma única instância compartilhada por todas as aplicações. Fechar o menu ou o terminal não interrompe o ciclo nem restaura os parâmetros. O estado permanece no kernel enquanto o módulo estiver carregado.

## Comandos

Os comandos podem ser executados pelo menu interativo ou diretamente no terminal, a partir da raiz do repositório.

| Menu | Comando no terminal | Descrição |
| --- | --- | --- |
| 1 | `sudo ./app ler` | Exibe a cor, o status do ciclo e o contador de transições. |
| 2 | `sudo ./app estado` | Consulta apenas a cor atual. |
| 3 | `sudo ./app tempos 800 400 1000` | Configura as durações dos três sinais. |
| 4 | `sudo ./app iniciar` | Retoma o ciclo. |
| 5 | `sudo ./app pausar` | Interrompe as transições, mantendo a cor atual. |
| 6 | `sudo ./app reiniciar` | Retorna ao vermelho, ativa o ciclo e zera o contador de transições. |
| 7 | `sudo ./app mudancas` | Consulta a quantidade de transições automáticas. |
| 8 | `sudo ./app escrever PAUSAR` | Envia um comando textual ao dispositivo. |
| 0 | — | Encerra o menu interativo. |

A opção 8 aceita `INICIAR`, `PAUSAR` ou `REINICIAR`, sem 
distinção entre maiúsculas e minúsculas.

### Controle do ciclo

| Comando | Ciclo ativo | Ciclo pausado |
| --- | --- | --- |
| `iniciar` | Mantém o ciclo e o prazo atual. | Retoma a cor atual com um período completo. |
| `pausar` | Mantém a cor e interrompe as transições. | Permanece pausado. |
| `reiniciar` | Retorna ao vermelho ativo e zera as transições. | Retorna ao vermelho ativo e zera as transições. |

As consultas e a configuração dos tempos funcionam nos dois estados, independentemente da cor. Não há comando para selecionar diretamente verde ou amarelo; essas cores são alcançadas pelo ciclo automático.

### Configurar os tempos

A ordem dos argumentos é **verde, amarelo, vermelho**, em milissegundos. Cada valor deve estar entre `200` e `60000`.

```bash
sudo ./app tempos 3000 1000 5000
```

A configuração acima define 3 segundos de verde, 1 segundo de amarelo e 5 segundos de vermelho. Os novos valores são utilizados no próximo agendamento de cada cor, sem alterar o prazo já programado. Para aplicar imediatamente um novo ciclo a partir do vermelho:

```bash
sudo ./app reiniciar
```

### Exemplo de utilização

```bash
# Configurar e iniciar um novo ciclo
sudo ./app tempos 3000 1000 5000
sudo ./app reiniciar

# Pausar e consultar o estado
sudo ./app pausar
sudo ./app ler
```

Exemplo de saída:

```text
Estado: VERMELHO | Ciclo: PAUSADO | Mudancas: 0
```

A cor e o contador dependem do momento da pausa. Para retomar e acompanhar o ciclo em tempo real:

```bash
sudo ./app iniciar
sudo watch -n 0.5 cat /dev/semaforo_virtual
```

Pressione `Ctrl+C` para encerrar o monitoramento. O ciclo continua ativo.

## Interface /dev

O arquivo `/dev/semaforo_virtual` permite acessar o driver diretamente, sem utilizar a aplicação `app`.

```bash
sudo cat /dev/semaforo_virtual
printf 'PAUSAR\n' | sudo tee /dev/semaforo_virtual
printf 'INICIAR\n' | sudo tee /dev/semaforo_virtual
printf 'REINICIAR\n' | sudo tee /dev/semaforo_virtual
```

As operações `open()`, `release()`, `read()` e `write()` são implementadas por `dev_open()`, `dev_release()`, `dev_read()` e `dev_write()` em [`semaforo.c`](semaforo.c).

### Comandos ioctl

Os quatro comandos são definidos em [`semaforo.h`](semaforo.h), tratados por `dev_ioctl()` e utilizados pela aplicação em 
[`app.c`](app.c).

| ioctl | Argumento (por ponteiro) | Comando da aplicação |
| --- | --- | --- |
| `IOCTL_SET_TEMPOS` | `struct semaforo_tempos` | `tempos V A R` |
| `IOCTL_GET_ESTADO` | `__s32` | `estado` |
| `IOCTL_CTRL_CICLO` | `__s32` | `pausar`, `iniciar`, `reiniciar` |
| `IOCTL_GET_MUDANCAS` | `__u64` | `mudancas` |

Os comandos `_IOW` recebem dados da aplicação; os comandos `_IOR` retornam dados do driver. As consultas podem utilizar 
um descritor `O_RDONLY`; as alterações exigem permissão de escrita.

`IOCTL_GET_ESTADO` retorna `0` (vermelho), `1` (verde) ou `2` (amarelo). `IOCTL_CTRL_CICLO` recebe `CICLO_PAUSAR` (`0`), `CICLO_INICIAR` (`1`) ou `CICLO_REINICIAR` (`2`).

## Interface /proc

Consultar o estado, os tempos configurados e as estatísticas:

```bash
cat /proc/semaforo_virtual
```

Alterar os tempos sem utilizar a aplicação:

```bash
printf '1200 500 1500\n' | sudo tee /proc/semaforo_virtual
```

A ordem e os limites são os mesmos do comando `tempos`. A interface `/proc` permite configurar durações e consultar informações, mas não controla diretamente o ciclo.

### Estatísticas

| Campo | Descrição |
| --- | --- |
| Mudanças de estado | Transições automáticas desde a carga ou o último reinício. |
| Tempo desde a carga | Tempo decorrido desde o carregamento do módulo. |
| Aberturas e fechamentos | Aberturas bem-sucedidas e liberações finais de `/dev`. |
| Leituras com dados | Leituras em `/dev` que retornaram bytes. |
| Escritas aceitas | Comandos textuais válidos recebidos em `/dev`. |
| Tentativas ioctl | Chamadas recebidas pelo driver, inclusive as rejeitadas. |

O comando `reiniciar` zera apenas o contador de transições, preservando os demais contadores e os tempos configurados.

## Testes

### Validação de parâmetros

Os comandos abaixo devem ser rejeitados por conterem tempos fora dos limites ou comandos inválidos:

```bash
sudo ./app tempos 100 400 1000
sudo ./app tempos 800 400 60001
sudo ./app escrever INVALIDO
printf '1000 500\n' | sudo tee /proc/
semaforo_virtual
```

A configuração anterior é preservada quando os tempos são rejeitados. O driver utiliza códigos de erro como `EINVAL` (argumento inválido), `EFAULT` (falha de acesso à memória do usuário), `EBADF` (descritor sem permissão de escrita) e `ENOTTY` (ioctl desconhecido).

### Acessos concorrentes

Com o módulo carregado, execute os comandos abaixo em Bash para realizar configurações e consultas simultâneas:

```bash
sudo ./app tempos 800 400 1000 &
sudo ./app tempos 1200 500 1500 &
sudo ./app ler &
wait
cat /proc/semaforo_virtual
```

A configuração resultante deve corresponder integralmente a um dos dois conjuntos de tempos. O `spinlock_t` protege o estado compartilhado, a configuração e os contadores contra acessos concorrentes das aplicações e do temporizador.

## Remoção do módulo

Encerre o menu e os demais clientes antes de executar:

```bash
sudo rmmod semaforo
lsmod | grep '^semaforo ' || echo 'Modulo removido'
test ! -e /dev/semaforo_virtual && echo '/dev removido'
test ! -e /proc/semaforo_virtual && echo '/proc removido'
make clean
```

A remoção encerra o temporizador de forma sincronizada e libera as interfaces, a classe e o registro do dispositivo. Uma sessão aberta em 
`/dev` impede a remoção normal do módulo.

## Arquivos e implementação

| Arquivo | Descrição |
| --- | --- |
| [`semaforo.c`](semaforo.c) | Driver de caracteres e temporizador do kernel. |
| [`semaforo.h`](semaforo.h) | Estados, estruturas, limites e comandos ioctl. |
| [`app.c`](app.c) | Aplicação cliente em C. |
| [`Makefile`](Makefile) | Compilação do módulo e da aplicação. |
| [`relatorio/`](relatorio/) | 
Relatório técnico do projeto. |

### Requisitos do projeto

| Requisito | Implementação |
| --- | --- |
| 1. Módulo carregável em C | `semaforo_init()` e `semaforo_exit()`. |
| 2. Interface `/proc` | `proc_create()`, `proc_show()` e `proc_write()`. |
| 3. Dispositivo em `/dev` | `alloc_chrdev_region()`, `cdev_add()` e `device_create()`. |
| 4. Operações de arquivo | `dev_open()`, `dev_release()`, `dev_read()` e `dev_write()`. |
| 5. Pelo menos três ioctl | 
Quatro comandos tratados por `dev_ioctl()`. |
| 6. Aplicação em C | `app.c`, com menu e comandos de terminal. |
| 7. Concorrência | `spin_lock_irqsave()` e `spin_unlock_irqrestore()`. |
| 8. Validação e erros | `configurar_tempos()`, validação dos comandos e códigos de retorno. |
| 9. Estatísticas | Contadores de utilização disponibilizados por `proc_show()`. |
| 10. Liberação de recursos | `semaforo_exit()` e tratamento de falhas na inicialização. |

## Relatório

O [relatório técnico](relatorio/relatorio.pdf) apresenta a fundamentação, os métodos, a implementação e os resultados do projeto.
