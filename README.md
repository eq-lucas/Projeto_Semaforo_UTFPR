# Controlador de semáforo virtual

UTFPR – Campo Mourão | BCC5002 – Sistemas Operacionais

- Lucas Ferreira Dias – RA a2534185
- Raul Baggio da Costa – RA a2707365
- Luis Henrique Farias dos Santos – RA a2722771

Módulo carregável do núcleo Linux que simula um semáforo de trânsito por meio de um dispositivo de caracteres. A aplicação cliente permite consultar o estado, configurar as durações e controlar o ciclo.

## Arquivos

- `semaforo.c`: implementação do módulo e do driver de caracteres.
- `semaforo.h`: estados, durações e comandos ioctl compartilhados.
- `app.c`: aplicação cliente em C, com menu e comandos diretos.
- `Makefile`: compilação do módulo e da aplicação.
- `relatorio/`: relatório técnico em PDF, código-fonte LaTeX e figuras.

## Compilação e carregamento

São necessários GCC, GNU Make e os cabeçalhos correspondentes ao núcleo Linux em execução. O projeto foi validado em uma máquina virtual com Linux Mint 22.1 e kernel 6.8.0-51-generic. Recomenda-se utilizar uma máquina virtual para executar o módulo.

Caso faltem dependências, no Linux Mint ou Ubuntu:

```bash
sudo apt install build-essential linux-headers-$(uname -r)
```

No diretório raiz do projeto, execute:

```bash
uname -r
make clean
make
sudo insmod ./semaforo.ko
lsmod | grep '^semaforo '
ls -l /dev/semaforo_virtual /proc/semaforo_virtual
```

O Makefile utiliza `/lib/modules/$(uname -r)/build` por padrão. Não é necessário recompilar o núcleo. O comando `make app` compila somente a aplicação cliente.

## Utilização

Para acessar o menu interativo:

```bash
sudo ./app
```

Selecione `0` para sair. Com o módulo carregado, também é possível executar os comandos individualmente:

```bash
sudo ./app ler
sudo ./app estado
sudo ./app tempos 800 400 1000
sudo ./app reiniciar
sudo ./app pausar
sudo ./app mudancas
sudo ./app iniciar
sudo ./app escrever PAUSAR
```

Para configurar e consultar o dispositivo pela interface `/proc`:

```bash
printf '1200 500 1500\n' | sudo tee /proc/semaforo_virtual
cat /proc/semaforo_virtual
```

As durações são informadas em milissegundos, na ordem **verde, amarelo, vermelho**. A entrada em `/proc` possui permissão 0644. As permissões do dispositivo em `/dev` dependem da configuração do sistema; os exemplos utilizam `sudo`.

## Funcionamento

- O módulo inicia em vermelho (5000 ms), com o ciclo ativo, seguindo para verde (5000 ms), amarelo (2000 ms) e novamente vermelho.
- Cada duração deve estar entre 200 e 60000 ms, inclusive. Os valores são validados pelo driver e passam a valer no próximo agendamento da respectiva cor.
- Pausar conserva a cor e o contador. Iniciar após uma pausa concede um período completo à cor atual; iniciar um ciclo já ativo mantém o prazo vigente. Reiniciar retorna ao vermelho ativo e zera o contador de transições.
- `/dev/semaforo_virtual`: disponibiliza as operações `open`, `release`, `read` e `write`. A leitura informa o estado, a situação do ciclo e as transições. A escrita aceita `INICIAR`, `PAUSAR` e `REINICIAR`. O reposicionamento no início permite uma nova consulta pelo mesmo descritor.
- `/proc/semaforo_virtual`: permite consultar a configuração e as estatísticas e configurar as três durações.
- Os quatro comandos ioctl são `IOCTL_SET_TEMPOS`, `IOCTL_GET_ESTADO`, `IOCTL_CTRL_CICLO` e `IOCTL_GET_MUDANCAS`.
- Um spinlock protege os dados compartilhados entre as operações das aplicações e o temporizador. O temporizador verifica o prazo vigente antes de realizar uma transição.
- As estatísticas incluem aberturas e fechamentos de `/dev`, leituras com dados, escritas textuais aceitas, tentativas de ioctl, mudanças de estado e tempo desde a carga. O reinício zera somente o contador de mudanças.

## Remoção e limpeza

Após encerrar todos os clientes, execute:

```bash
sudo rmmod semaforo
lsmod | grep '^semaforo ' || echo "Modulo removido"
test ! -e /dev/semaforo_virtual && echo "Interface /dev removida"
test ! -e /proc/semaforo_virtual && echo "Interface /proc removida"
test ! -e /sys/class/semaforo_class && echo "Classe removida"
sudo dmesg | tail -n 20
make clean
```

A remoção é recusada enquanto houver uma abertura do dispositivo. A rotina de finalização encerra o temporizador de forma sincronizada e libera os recursos registrados pelo módulo.

## Relatório

O [relatório técnico](relatorio/relatorio.pdf) apresenta a fundamentação, a implementação, os procedimentos e os resultados experimentais do projeto.
