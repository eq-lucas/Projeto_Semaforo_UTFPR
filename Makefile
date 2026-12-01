# Compilação do módulo de kernel e da aplicação cliente.
ifneq ($(KERNELRELEASE),)
# O Kbuild utiliza este alvo para gerar semaforo.ko.
obj-m := semaforo.o
else
# Cabeçalhos do kernel em execução; KDIR pode ser informado externamente.
KDIR ?= /lib/modules/$(shell uname -r)/build
CFLAGS ?= -O2 -Wall -Wextra -Wpedantic

.PHONY: all modulo clean
all: app modulo

# Compila o cliente em espaço de usuário.
app: app.c semaforo.h
	$(CC) $(CPPFLAGS) $(CFLAGS) -std=c11 app.c $(LDFLAGS) -o $@

# Delega a compilação do módulo ao sistema de compilação do kernel.
modulo:
	@test -f "$(KDIR)/Makefile" || { echo "Instale os cabeçalhos do kernel em execução (linux-headers-$$(uname -r))." >&2; exit 1; }
	$(MAKE) -C "$(KDIR)" M="$(CURDIR)" modules

# Remove o executável e os arquivos gerados pelo Kbuild.
clean:
	$(RM) app
	@if test -f "$(KDIR)/Makefile"; then $(MAKE) -C "$(KDIR)" M="$(CURDIR)" clean; fi
endif
