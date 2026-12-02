# Controlador de semáforo virtual

UTFPR – Campo Mourão | BCC5002 – Sistemas Operacionais

- Lucas Ferreira Dias – RA a2534185
- Raul Baggio da Costa – RA a2707365
- Luis Henrique Farias dos Santos – RA a2722771

## Arquivos

- `semaforo.c`: módulo do kernel e driver de caracteres.
- `semaforo.h`: estados, durações e quatro comandos ioctl compartilhados.
- `app.c`: aplicação cliente em C, com menu e comandos diretos.
- `Makefile`: compilação do módulo e da aplicação.

## Compilação e execução manual

Utilize uma VM Linux Mint com GCC, make e os cabeçalhos correspondentes ao kernel em execução. Não é necessário recompilar o kernel. Recomenda-se um snapshot antes dos testes do módulo.

Na pasta extraída do projeto:

```bash
uname -r
make
sudo insmod ./semaforo.ko
lsmod | grep '^semaforo '
ls -l /dev/semaforo_virtual /proc/semaforo_virtual
cat /proc/semaforo_virtual
sudo ./app
```

Use `0` para sair do menu. Com o módulo ainda carregado, é possível executar os comandos abaixo individualmente:

```bash
sudo ./app ler
sudo ./app estado
sudo ./app tempos 800 400 1000
sudo ./app reiniciar
sudo ./app pausar
sudo ./app mudancas
sudo ./app iniciar
sudo ./app escrever PAUSAR
printf '1200 500 1500\n' | sudo tee /proc/semaforo_virtual
cat /proc/semaforo_virtual
```

Os tempos são informados em milissegundos, na ordem **verde, amarelo, vermelho**. A interface `/proc` aceita leitura por todos e escrita pelo proprietário (root). As permissões de `/dev` dependem das regras do sistema; utiliza-se `sudo` nos exemplos.

Após encerrar todos os clientes e concluir os testes:

```bash
sudo rmmod semaforo
sudo dmesg | tail -n 20
make clean
```

Se faltarem ferramentas de compilação ou cabeçalhos, confirme o kernel ativo e instale os pacotes correspondentes somente se necessário. O Makefile usa `/lib/modules/$(uname -r)/build` por padrão. `make app` compila apenas o cliente.

## Comportamento do dispositivo

- O módulo inicia em vermelho, com o ciclo ativo: vermelho (5000 ms), verde (5000 ms), amarelo (2000 ms), repetindo a sequência.
- O driver aceita três durações inteiras de 200 a 60000 ms. O cliente verifica o formato numérico e envia os valores ao driver, que valida o intervalo. Uma alteração passa a valer no próximo agendamento da cor correspondente.
- Pausar conserva a cor e o contador. Iniciar após uma pausa concede um período completo à cor atual. Reiniciar volta ao vermelho ativo e zera o contador de transições automáticas.
- `/dev/semaforo_virtual`: leitura de estado, ciclo e transições; escrita dos comandos `INICIAR`, `PAUSAR` e `REINICIAR`. O reposicionamento no início permite nova consulta pelo mesmo descritor.
- `/proc/semaforo_virtual`: consulta de configuração e estatísticas; escrita de exatamente três durações.
- `IOCTL_SET_TEMPOS`, `IOCTL_GET_ESTADO`, `IOCTL_CTRL_CICLO` e `IOCTL_GET_MUDANCAS` realizam os quatro controles binários.
- Um spinlock protege os dados compartilhados pelo temporizador e pelas operações das aplicações. O callback verifica o prazo vigente antes de mudar a cor.
- As estatísticas acumulam desde a carga: aberturas e fechamentos de `/dev`, leituras que retornam dados, escritas textuais aceitas e tentativas de ioctl. Somente o contador de mudanças é zerado no reinício. O tempo desde a carga não equivale ao tempo em que o ciclo permaneceu ativo.

Os resultados e as capturas para o relatório devem ser obtidos em execução real na VM. O roteiro acima é uma referência básica de uso; a validação completa inclui concorrência com o ciclo ativo, entradas inválidas e remoção das interfaces.
