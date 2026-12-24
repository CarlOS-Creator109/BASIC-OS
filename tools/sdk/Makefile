# Makefile del kit de desarrollo de BASIC-OS 0008
#   make                 compila los ejemplos de C (MIDEMO.BIN, HOLAC.BIN y, si tienes musl-gcc, HOLA3.ELF)
#   make meter IMG=super-basicos.img    los mete en la imagen (y los de Ruby, Python y BASIC a /HOME/BOS)
#   make probar IMG=super-basicos.img   abre QEMU con esa imagen
#   make herramientas    vuelve a compilar mkbfs y mkreloc desde tools/src (si los que vienen no te corren)
IMG ?= super-basicos.img
BOSGCC := tools/bos-gcc
MKBFS := tools/mkbfs

C3 := $(shell command -v musl-gcc 2>/dev/null)
TODO := ejemplos/c-ventana/MIDEMO.BIN ejemplos/c-consola/HOLAC.BIN $(if $(C3),ejemplos/anillo3/HOLA3.ELF)

all: $(TODO)
	@echo "Listo. Para meterlos en la imagen: make meter IMG=super-basicos.img"

ejemplos/c-ventana/MIDEMO.BIN: ejemplos/c-ventana/MIDEMO.c
	$(BOSGCC) $< -o $@
ejemplos/c-consola/HOLAC.BIN: ejemplos/c-consola/HOLAC.c
	$(BOSGCC) $< -o $@
ejemplos/anillo3/HOLA3.ELF: ejemplos/anillo3/hola3.c
	musl-gcc -static-pie -Os $< -o $@

meter: all
	@test -f "$(IMG)" || { echo "no encuentro $(IMG): pasa la imagen con IMG=ruta/super-basicos.img"; exit 1; }
	$(MKBFS) meter $(IMG) ejemplos/c-ventana/MIDEMO.BIN /APPS
	$(MKBFS) meter $(IMG) ejemplos/c-consola/HOLAC.BIN /APPS
	$(if $(C3),$(MKBFS) meter $(IMG) ejemplos/anillo3/HOLA3.ELF /BIN)
	for f in ejemplos/ruby/* ejemplos/python/* ejemplos/basic/*; do $(MKBFS) meter $(IMG) $$f /HOME/BOS || exit 1; done

probar:
	./probar.sh $(IMG)

herramientas:
	gcc -O2 -w -Itools/src -DBFS_HOST -o tools/mkbfs tools/src/mkbfs.c tools/src/bfs.c
	gcc -O2 -w -o tools/mkreloc tools/src/mkreloc.c

clean:
	rm -f ejemplos/*/*.BIN ejemplos/*/*.ELF

.PHONY: all meter probar herramientas clean
