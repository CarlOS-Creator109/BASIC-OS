# Makefile - PC BASIC
#
#   make          construye todas las versiones: pc-basic.img (64 bits), pc-basic32.img (32 bits),
#                 pc-basic-doom.img (con DOOM) y pc-basic-video.img (solo si existe el video, ver VIDEO)
#   make 64 / make 32 / make doom / make video   una sola version
#   make bas2bin  tools/bas2bin/bas2bin: compila .BAS a .BIN de la tienda (tambien esta en PKG, tecla C)
#   make super    super-basicos.img: 64 y 32 bits en un solo disco con menu, y una sola particion con
#                 DOOM, el video (si existe), Linux y NET.BIN que ven los dos (ver tools/super/super.asm).
#                 La particion es BFS; SUPER_FS=fat para la FAT16 de antes
#   make run      la arranca en QEMU
#   make test     prueba el interprete en el host (sin arrancar el SO)
#   make clean

# sectores reservados para el kernel. 64 bits: 760 (380 KB; max 760: en memoria va de 0x10000 a 0x6F000 y en 0x70000
# estan las tablas de pagina), con SAVE en el LBA 776 y /SYS en el 2064. 32 bits: 322 (161 KB; 306 hasta la 0007) y /SYS en el 328.
# ARCH=64 (por defecto): PC BASIC de 64 bits.  ARCH=32: variante de 32 bits (modo protegido, sin paginacion);
# corre en cualquier CPU i686 y en emuladores x86 de 32 bits (v86, en el navegador). 'make 32' la arma en build32/
# con el mismo codigo, sin tocar los .o de 64 bits.
# Salida corta al estilo del kernel Linux ("  CC      kernel.o"); make V=1 la da completa, como antes.
V ?= 0
ifeq ($(V),1)
KQ =
else
KQ = $(CURDIR)/tools/kq
.SILENT:
MAKEFLAGS += --no-print-directory
endif
LD      := $(if $(KQ),$(KQ) LD ld,ld)
OBJCOPY := $(if $(KQ),$(KQ) OBJCOPY objcopy,objcopy)
NASM    := $(if $(KQ),$(KQ) AS nasm,nasm)
HOSTCC  := $(if $(KQ),$(KQ) HOSTCC cc,cc)
ARCH    ?= 64
CC      := $(if $(KQ),$(KQ) CC gcc,gcc)
ifeq ($(ARCH),32)
KSECT   := 322
MKSYSL  :=
# Errores, no avisos. GCC 14 ascendio a error varias cosas que GCC 13 solo avisaba (pasar un int donde
# va un puntero, llamar a una funcion sin declarar...). Si cada quien compila con un GCC distinto, al de
# la version vieja le pasan desapercibidas y al otro no le compila. Poniendolas aqui fallan igual en los dos.
DUROS := -Werror=implicit-function-declaration -Werror=incompatible-pointer-types \
         -Werror=int-conversion -Werror=implicit-int

CFLAGS  := -std=gnu17 -m32 -march=i686 -ffreestanding -fno-pic -fno-pie -fno-stack-protector \
           -fno-builtin -fno-asynchronous-unwind-tables -fcf-protection=none \
           -mgeneral-regs-only -O2 -Wall -Wextra -Wno-int-to-pointer-cast -Wno-pointer-to-int-cast $(DUROS)
LDEMU   := elf_i386
ENTRYO  := entry32.o
LIBO    := lib.o lib32.o
else
KSECT   := 760
MKSYSL  := --l64
CFLAGS  := -std=gnu17 -m64 -ffreestanding -fno-pic -fno-pie -fno-stack-protector \
           -fno-builtin -fno-asynchronous-unwind-tables -fcf-protection=none \
           -mgeneral-regs-only -mno-red-zone -mcmodel=small -O2 -Wall -Wextra $(DUROS)
LDEMU   := elf_x86_64
ENTRYO  := entry.o
LIBO    := lib.o
endif
LDFLAGS := -m $(LDEMU) -z max-page-size=0x1000 -T linker.ld -nostdlib -z noexecstack --no-warn-rwx-segments

OBJS := $(ENTRYO) kernel.o wtkcore.o vga.o kbd.o $(LIBO) ram.o task.o irq.o bmg.o bfs.o bosfs.o ext4.o sysinfo.o basic.o store.o pci.o mouse.o bios.o blk.o fs.o mmio.o usb.o \
        hda.o ac97.o audio.o atapi.o cd.o sys.o module.o elfmod.o fd.o fb.o vgpu.o binload.o user.o smp.o perf.o ahci.o

# todas las versiones; la de video solo si hay un .BVC (make VIDEO=mi.bvc)
VIDEO ?= VIDEO.BVC
ALLIMGS := pc-basic.img pc-basic32.img pc-basic-doom.img $(if $(wildcard $(VIDEO)),pc-basic-video.img)
all: $(ALLIMGS) tools/bas2bin/bas2bin
	@echo "Listo: $(ALLIMGS)"
	@$(if $(wildcard $(VIDEO)),,echo "(sin pc-basic-video.img: no existe $(VIDEO); usa make VIDEO=archivo.bvc)")
64: pc-basic.img
doom: pc-basic-doom.img
video: pc-basic-video.img

boot.bin: boot.asm Makefile
	$(NASM) -f bin -DKERNEL_SECTORS=$(KSECT) $< -o $@

stage2.bin: stage2.asm
	$(NASM) -f bin $< -o $@
	@[ $$(stat -c %s $@) -eq 2048 ] || { echo "stage2 debe medir 2048 bytes"; exit 1; }

thunk.bin: thunk.asm
	$(NASM) -f bin $< -o $@

smpt.bin: smpt.asm
	$(NASM) -f bin $< -o $@

thunk32.bin: thunk32.asm
	$(NASM) -f bin $< -o $@

entry32.o: entry32.asm thunk32.bin
	$(NASM) -f elf32 $< -o $@

entry.o: entry.asm thunk.bin smpt.bin
	$(NASM) -f elf64 $< -o $@

%.o: %.c kernel.h basic.h store.h fs.h kapi.h audio.h cd.h sys.h module.h bfs.h bosfs.h ext4.h version.h
	$(CC) $(CFLAGS) $(if $(filter $@,$(KOS)),$(KOSFLAGS)) -c $< -o $@

# drivers y codigo que corre poco se compilan con -Os para que el kernel quepa en KSECT (los gcc nuevos, como el
# de Arch, hacen el codigo mas grande con -O2). basic.o paso a -Os con ring 3 (ahorra ~11 KB). VGA y audio siguen en -O2.
KOS      := ahci.o smp.o perf.o fb.o bmg.o basic.o user.o binload.o fd.o elfmod.o task.o kbd.o irq.o vgpu.o bfs.o bosfs.o ext4.o kernel.o sysinfo.o store.o pci.o mouse.o bios.o blk.o fs.o mmio.o usb.o hda.o ac97.o atapi.o cd.o sys.o module.o ram.o
KOSFLAGS := -Os
ifeq ($(ARCH),32)
KOS      += audio.o      # el de 32 bits (v86 en la web) tiene pocos sectores: con WTK en el kernel no cabia
KOS      += vga.o        # con WTK 2 (slider, textview...) tampoco: en 32 bits VGA va con -Os (~6 KB menos, dibuja algo mas lento)
KOSFLAGS := -Oz          # 0008: la 0007 cabia por 8 bytes; -Oz (gcc 12 o mas nuevo) deja sitio
endif
# WTK del kernel (kapi 19): sys/wtk.h compilado una vez, con -Os para que quepa en KSECT
wtkcore.o: wtkcore.c sys/wtk.h sys/ui.h kapi.h
	$(CC) $(CFLAGS) $(KOSFLAGS) -I. -Wno-unused-function -c $< -o $@

# ---- programas de anillo 3 (user/*.c -> user/bin/NOMBRE.ELF) --------------------------------------
# Se compilan con musl. Los .ELF van EN EL REPO, asi que quien no tenga musl-gcc arma la imagen igual con
# los que ya estan: si falta, se AVISA y se sigue, sin dar error.
#
# OJO, esto importa: basic.c es el MISMO archivo en los dos anillos. Si lo cambias y no tienes musl-gcc,
# el BASIC de anillo 0 se rehace pero BASIC3.ELF se queda con el codigo viejo, y los dos dejan de ser el
# mismo interprete sin que nada lo diga. Por eso 'make user' avisa, y el aviso sale tambien al armar la
# imagen. Con musl-gcc instalado esto se rehace solo.
#
# El wrapper no siempre queda en el PATH (segun la distro y el paquete puede vivir en /usr/lib/musl/bin),
# asi que se busca en los dos sitios. Para usar otro:  make user MUSL=/ruta/a/musl-gcc
MUSL := $(firstword $(shell command -v musl-gcc 2>/dev/null) $(wildcard /usr/lib/musl/bin/musl-gcc) musl-gcc)
MUSLFLAGS := -static-pie -Os -I. -w
have_musl = command -v $(MUSL) > /dev/null 2>&1
MUSLFLAGS2 := -Os -I. -w

# ---- enlazado de los programas de anillo 3 ---------------------------------------------------
# El cargador (elf_ok/load_elf en user.c) solo acepta ELF64 x86-64 **static-pie**. Ni dinamico ni
# -static a secas: los dos dan ?BAD MODULE ERROR dentro del sistema.
#
# El problema: en varias distribuciones (Arch entre ellas) el musl-gcc.specs no conoce rcrt1.o, asi
# que -static-pie se cae calladito a enlace dinamico. Compila bien y falla alla dentro. Para saber
# si te pasa:  grep -c rcrt1 /usr/lib/musl/lib/musl-gcc.specs   (0 = te pasa)
#
# Aqui se detecta y se reintenta enlazando a mano contra rcrt1.o.
MUSLLIB := $(patsubst %/,%,$(dir $(firstword $(wildcard /usr/lib/musl/lib/rcrt1.o) \
                                             $(wildcard /usr/lib/x86_64-linux-musl/rcrt1.o) \
                                             $(wildcard /usr/lib/musl/rcrt1.o))))
MUSLINC := $(firstword $(wildcard /usr/lib/musl/include) $(wildcard /usr/include/x86_64-linux-musl))

es_dinamico = readelf -l $(1) 2>/dev/null | grep -q INTERP

# $(call MUSLBUILD, fuentes, salida)
define MUSLBUILD
	@set -e; \
	if ! $(have_musl); then echo "  SIN MUSL-GCC: $(2) se queda como esta"; exit 0; fi; \
	set -x; $(MUSL) $(MUSLFLAGS) $(1) -o $(2); set +x; \
	if command -v readelf > /dev/null 2>&1 && $(call es_dinamico,$(2)); then \
	  if [ -n "$(MUSLLIB)" ] && [ -n "$(MUSLINC)" ]; then \
	    echo "  (tu musl-gcc ignora -static-pie; reenlazando a mano contra $(MUSLLIB)/rcrt1.o)"; \
	    set -x; gcc -static-pie $(MUSLFLAGS2) -nostdinc -nostdlib -isystem $(MUSLINC) \
	        $(MUSLLIB)/rcrt1.o $(1) -L$(MUSLLIB) -lc -o $(2); set +x; \
	  fi; \
	fi; \
	if command -v readelf > /dev/null 2>&1 && $(call es_dinamico,$(2)); then \
	  echo ""; \
	  echo "ERROR: $(2) salio DINAMICO, no static-pie."; \
	  echo "  El sistema no tiene cargador dinamico: ese programa daria ?BAD MODULE ERROR."; \
	  echo "  rcrt1.o encontrado en: $(MUSLLIB)      cabeceras: $(MUSLINC)"; \
	  echo "  Si alguno de los dos sale vacio, ahi esta el motivo."; \
	  echo ""; \
	  rm -f $(2); exit 1; \
	fi
endef



user/bin/BASIC3.ELF: user/basic3.c basic.c basic.h store.c store.h fs.h
	$(call MUSLBUILD,user/basic3.c basic.c store.c,$@)

define UPROG
user/bin/$(shell echo $(1) | tr a-z A-Z).ELF: user/$(1).c
	$$(call MUSLBUILD,user/$(1).c,$$@)
endef
UPROGS := $(filter-out basic3,$(basename $(notdir $(wildcard user/*.c))))
$(foreach p,$(UPROGS),$(eval $(call UPROG,$(p))))

user: user/bin/BASIC3.ELF $(foreach p,$(UPROGS),user/bin/$(shell echo $(p) | tr a-z A-Z).ELF)
	@$(have_musl) || echo "OJO: no hay musl-gcc. Instala musl y, si el comando no te queda en el PATH, mira en /usr/lib/musl/bin"
.PHONY: user

# basic.o cambio de banderas (-Os) y store/sys de layout: que se rehagan si cambia el Makefile
basic.o store.o sys.o: Makefile

kernel.elf: $(OBJS) linker.ld
	$(LD) $(LDFLAGS) $(OBJS) -o $@

kernel.bin: kernel.elf
	$(OBJCOPY) -O binary $< $@
	@size=$$(stat -c %s $@); max=$$(( $(KSECT) * 512 )); \
	 echo "kernel.bin: $$size bytes (maximo $$max)"; \
	 [ $$size -le $$max ] || { echo "El kernel no cabe: pasa mas archivos a KOS (-Os); en 64 bits el maximo es 760 sectores"; exit 1; }

# ---- modulos de /SYS: el escritorio y las apps NO van en el kernel, van como archivos dentro de la imagen ----
#
# Dos formatos:
#   ELF64 PIE  (64 bits, por omision)  - sin direccion de enlace: el kernel los pone donde quiera y
#                                        elf64_load() aplica las reubicaciones. Sin mapa que cuadrar.
#   PCBM plano (32 bits, o MODFMT=pcbm) - formato clasico, cada modulo a su direccion fija y
#                                        tools/layout.py vigilando que no se pisen.
# El cargador del kernel (module.c) reconoce los dos por la cabecera, asi que conviven.
MODFMT ?= $(if $(filter 32,$(ARCH)),pcbm,elf)

# Modulos que NO pueden ser PIE y se quedan en PCBM aunque MODFMT=elf:
#   BASHTERM, TINYCORE  saltan a Linux por h32_bp, una direccion absoluta de verdad
#   SAY                 se compila con banderas propias (SSE) que no admiten -fPIE
# Los demas se reubican solos, asi que su MODBASE de abajo ya no se usa (se deja por si vuelves a pcbm).
MODPCBM := BASHTERM TINYCORE SAY
es_elf = $(if $(filter elf,$(MODFMT)),$(if $(filter $(1),$(MODPCBM)),,si),)

MODLD := $(LD) -m $(LDEMU) -T mod.ld -nostdlib -z noexecstack --no-warn-rwx-segments
MODLDPIE := $(LD) -m $(LDEMU) -pie --no-dynamic-linker -T modpie.ld -nostdlib -z noexecstack --no-warn-rwx-segments
MODCFLAGS_PIE := $(filter-out -fno-pic -fno-pie -O2,$(CFLAGS)) -fPIE -DMOD_ELF -Os
SYSDIR := sys
SYSFILES := GUI.SYS=$(SYSDIR)/GUI.SYS PONG.APP=$(SYSDIR)/PONG.APP CALC.APP=$(SYSDIR)/CALC.APP \
            FONDOFX.ELF=$(SYSDIR)/FONDOFX.ELF FILES.APP=$(SYSDIR)/FILES.APP YAAI.APP=$(SYSDIR)/YAAI.APP BASHTERM.APP=$(SYSDIR)/BASHTERM.APP TINYCORE.APP=$(SYSDIR)/TINYCORE.APP NET.APP=$(SYSDIR)/NET.APP BN.APP=$(SYSDIR)/BN.APP DOOM.APP=$(SYSDIR)/DOOM.APP PKG.APP=$(SYSDIR)/PKG.APP FORO.APP=$(SYSDIR)/FORO.APP IA.APP=$(SYSDIR)/IA.APP INSTALL.APP=$(SYSDIR)/INSTALL.APP PLAY.APP=$(SYSDIR)/PLAY.APP SAY.APP=$(SYSDIR)/SAY.APP COSMOS.APP=$(SYSDIR)/COSMOS.APP EDITOR.APP=$(SYSDIR)/EDITOR.APP MEZCLA.APP=$(SYSDIR)/MEZCLA.APP C64.APP=$(SYSDIR)/C64.APP CONFIG.APP=$(SYSDIR)/CONFIG.APP MIDI.APP=$(SYSDIR)/MIDI.APP PONG.BAS=$(SYSDIR)/pong.bas FONT.BIN=FONT.BIN \
            $(foreach i,$(wildcard icons/*.icb),$(shell echo $(notdir $(i)) | tr a-z A-Z)=$(i))

# ARCH=32: estas apps dependen del modo largo (arrancan Linux de 64 bits, iPXE de 64 bits o el motor DOOM de 64 bits)
ifeq ($(ARCH),32)
NO32 := BASHTERM TINYCORE NET BN DOOM COSMOS C64
SYSFILES := $(filter-out $(addsuffix .APP=%,$(NO32)) FONDOFX.ELF=%,$(SYSFILES))
endif
SYSPATHS := $(foreach f,$(SYSFILES),$(lastword $(subst =, ,$(f))))

# Las fuentes (cirilico, kanas, texturas, la del logo) no van dentro del kernel: son datos y
# pesaban ~18 KB de binario, que dejaban la build de 32 bits sin margen. Van en /SYS y el kernel
# las carga al arrancar. Si falta el archivo, la consola se queda con CP437 y funciona igual.
FONT.BIN: font_bos.h font_ext.h tools/mkfont.py
	python3 tools/mkfont.py

# los modulos de /SYS se compilan con -Os: el area /SYS de la imagen es fija (276 sectores) y con -O2 los
# GCC nuevos (Arch) ya no cabian. La velocidad casi no cambia: el trabajo pesado lo hace el kernel.
$(SYSDIR)/%.o: $(SYSDIR)/%.c kapi.h mod_head.h $(SYSDIR)/ui.h $(SYSDIR)/wtk.h $(SYSDIR)/binwin.h $(SYSDIR)/fatw.h
	$(CC) $(filter-out -O2,$(CFLAGS)) -Os -I. -c $< -o $@

# los mismos fuentes compilados como PIE, para los modulos ELF (el kernel va -fno-pie y no se pueden mezclar)
$(SYSDIR)/%.pie.o: $(SYSDIR)/%.c kapi.h mod_head.h $(SYSDIR)/ui.h $(SYSDIR)/wtk.h $(SYSDIR)/binwin.h $(SYSDIR)/fatw.h
	$(CC) $(MODCFLAGS_PIE) -I. -c $< -o $@
lib.pie.o: lib.c
	$(CC) $(MODCFLAGS_PIE) -I. -c $< -o $@
LIBO_PIE := lib.pie.o

# el escritorio: gui.c (con gui_fx.h, gui_wall.h y el arte de deskart.h) + guiimg.c (stb_image para los fondos con foto)
GUIDEPS := version.h $(SYSDIR)/gui_fx.h $(SYSDIR)/gui_wall.h $(SYSDIR)/gui_plug.h $(SYSDIR)/deskart.h
# FONDOFX.ELF: los fondos animados con gcc normal (-O2, SSE2) para que el escritorio los pinte en todos los nucleos.
# Solo SSE2 (el piso de x86-64): corre en cualquier PC de 64 bits, la Turion II incluida. -mstackrealign por si el
# kernel llama con la pila alineada a 8.
FXFLAGS := -m64 -std=gnu17 -O2 -msse2 -mstackrealign -mno-red-zone -ffreestanding -fno-stack-protector \
           -fcf-protection=none -fPIE -static-pie -nostdlib -nostartfiles -Wl,-e,fx_main -Wl,-z,noexecstack \
           -I. -I$(SYSDIR) -Wall -Wno-unused-function
$(SYSDIR)/FONDOFX.ELF: $(SYSDIR)/fondofx.c $(GUIDEPS) $(SYSDIR)/ui.h kapi.h
	$(CC) $(FXFLAGS) $< -o $@
$(SYSDIR)/gui.o $(SYSDIR)/gui.pie.o: $(GUIDEPS)
GUIIMG_FLAGS = $(LIBC_INC) -Wno-unused-function -Wno-sign-compare -Wno-unused-parameter -Wno-implicit-fallthrough
$(SYSDIR)/guiimg.o: $(SYSDIR)/guiimg.c tools/netsurf/stb_image.h
	$(CC) $(filter-out -O2,$(CFLAGS)) -Os $(GUIIMG_FLAGS) -c $< -o $@
$(SYSDIR)/guiimg.pie.o: $(SYSDIR)/guiimg.c tools/netsurf/stb_image.h
	$(CC) $(MODCFLAGS_PIE) $(GUIIMG_FLAGS) -c $< -o $@

ifeq ($(MODFMT),elf)
$(SYSDIR)/GUI.SYS: $(SYSDIR)/gui.pie.o $(SYSDIR)/guiimg.pie.o $(LIBO_PIE) modpie.ld
	$(MODLDPIE) $(SYSDIR)/gui.pie.o $(SYSDIR)/guiimg.pie.o $(LIBO_PIE) -o $@
else
$(SYSDIR)/GUI.SYS: $(SYSDIR)/gui.o $(SYSDIR)/guiimg.o $(LIBO) mod.ld
	$(MODLD) --defsym=MODBASE=0x300000 $(SYSDIR)/gui.o $(SYSDIR)/guiimg.o $(LIBO) -o $(SYSDIR)/gui.elf
	$(OBJCOPY) -O binary $(SYSDIR)/gui.elf $@
endif

# Cada app de ventana se enlaza a su propia direccion para poder estar abierta a la vez.
# La ranura de cada una tiene que ser MAS GRANDE que su span (codigo + datos + bss): si el bss de
# una llega a donde se carga otra, al cargar la segunda se le borran las variables a la primera.
# 'make layout' muestra el mapa y 'tools/layout.py' lo revisa solo antes de armar la imagen.
# Reparto actual (0x400000-0x580000; iPXE se carga en 0x700000, no pasar de 0x6F0000):
define APP_ELF
$(SYSDIR)/$(1).APP: $(SYSDIR)/$(2).pie.o $(LIBO_PIE) modpie.ld
	$$(MODLDPIE) $(SYSDIR)/$(2).pie.o $$(LIBO_PIE) -o $$@
endef
define APP_PCBM
$(SYSDIR)/$(1).APP: $(SYSDIR)/$(2).o $(LIBO) mod.ld
	$(MODLD) --defsym=MODBASE=$(3) $(SYSDIR)/$(2).o $(LIBO) -o $(SYSDIR)/$(2).elf
	$(OBJCOPY) -O binary $(SYSDIR)/$(2).elf $$@
endef
define APP
$(if $(call es_elf,$(1)),$(call APP_ELF,$(1),$(2),$(3)),$(call APP_PCBM,$(1),$(2),$(3)))
endef
$(eval $(call APP,PONG,pong,0x400000))
$(eval $(call APP,CALC,calc,0x410000))
$(eval $(call APP,FILES,files,0x420000))
$(eval $(call APP,YAAI,yaai,0x440000))
$(eval $(call APP,BASHTERM,bashterm,0x450000))
$(eval $(call APP,TINYCORE,tinycore,0x460000))
$(eval $(call APP,NET,net,0x470000))
$(eval $(call APP,DOOM,doomapp,0x480000))
$(eval $(call APP,PKG,pkg,0x490000))
$(eval $(call APP,FORO,foro,0x4D0000))
$(eval $(call APP,IA,ia,0x4E0000))
$(eval $(call APP,INSTALL,install,0x4F0000))
$(eval $(call APP,PLAY,play,0x500000))
$(eval $(call APP,SAY,say,0x510000))
$(eval $(call APP,COSMOS,cosmosapp,0x540000))
$(eval $(call APP,BN,bnapp,0x550000))
$(eval $(call APP,EDITOR,editor,0x560000))
$(eval $(call APP,MEZCLA,mezcla,0x580000))
$(eval $(call APP,C64,c64launch,0x590000))
$(eval $(call APP,CONFIG,config,0x5B0000))
$(eval $(call APP,MIDI,midi,0x5C0000))
$(SYSDIR)/midi.pie.o $(SYSDIR)/midi.o: $(SYSDIR)/midisyn.h
# TECLA.APP: comprobador de teclado (scancodes de pulsar y soltar). No viaja en la imagen;
# para meterlo, anade TECLA.APP=$(SYSDIR)/TECLA.APP a SYSFILES.
$(eval $(call APP,TECLA,tecla,0x5A0000))

# SAY usa SSE2 (el modulo lo activa solo): sin -mgeneral-regs-only y sin libm
$(SYSDIR)/say.o: $(SYSDIR)/say.c kapi.h mod_head.h
	$(CC) $(filter-out -mgeneral-regs-only,$(CFLAGS)) -msse2 -mfpmath=sse -fno-math-errno -fno-strict-aliasing -mstackrealign -I. -c $< -o $@

# mapa de memoria de los modulos de /SYS (ver tools/layout.py)
layout: $(SYSPATHS)
	python3 tools/layout.py --tabla $(filter %.APP %.SYS,$(SYSPATHS))
.PHONY: layout

pc-basic.img: boot.bin stage2.bin kernel.bin $(SYSPATHS) tools/mksys.py
	dd if=/dev/zero of=$@ bs=512 count=2880 status=none
	dd if=boot.bin   of=$@ conv=notrunc status=none
	dd if=stage2.bin of=$@ bs=512 seek=1 conv=notrunc status=none
	dd if=kernel.bin of=$@ bs=512 seek=5 conv=notrunc status=none
	@python3 tools/layout.py $(if $(filter elf,$(MODFMT)),$(foreach m,$(MODPCBM),$(wildcard $(SYSDIR)/$(m).APP)),$(filter %.APP %.SYS,$(SYSPATHS)))
	python3 tools/mksys.py $(MKSYSL) $@ $(SYSFILES)
	@echo "Imagen lista: $@"

# ---- DOOM: el motor (PureDOOM) no cabe en /SYS: DOOM.BIN va en la particion FAT con el WAD (ver tools/doom/README.txt) ----
DOOMDIR := tools/doom
$(SYSDIR)/doom.o: $(SYSDIR)/doom.c kapi.h mod_head.h $(DOOMDIR)/PureDOOM.h
	$(CC) $(CFLAGS) -w -I. -I$(DOOMDIR) -c $< -o $@

# DOOM.ELF: el mismo motor como ELF64 PIE. El kernel le presta bancos y lo pone donde quiera (binload.c),
# asi que ya no choca con BN.BIN, que vive justo en 0x4000000. DOOM.BIN se sigue generando para los
# sistemas viejos (x86 de 32 bits) y para quien tenga una imagen anterior.
$(SYSDIR)/doom.pie.o: $(SYSDIR)/doom.c kapi.h mod_head.h $(DOOMDIR)/PureDOOM.h
	$(CC) $(MODCFLAGS_PIE) -w -I. -I$(DOOMDIR) -c $< -o $@
DOOM.ELF: $(SYSDIR)/doom.pie.o $(LIBO_PIE) modpie.ld
	$(MODLDPIE) $(SYSDIR)/doom.pie.o $(LIBO_PIE) -o $@
	@ls -l $@ | awk '{print "DOOM.ELF: " $$5 " bytes (ELF64 PIE)"}'

# ---- C64: emulador de Commodore 64. El nucleo (tools/c64/c64.c) se prueba en Linux con tools/c64/c64test.c.
#      C64.ELF va en la particion (como DOOM.ELF) y C64.APP, el lanzador, en /SYS. ROMs y .PRG en /C64:
#      /C64/ABIERTAS = Open ROMs de MEGA65 (LGPL-3.0+); si pones los originales en /C64 se usan esos. Solo 64 bits. ----
C64DIR := tools/c64
C64ROMS := $(C64DIR)/roms/BASIC.ROM $(C64DIR)/roms/KERNAL.ROM $(C64DIR)/roms/CHARGEN.ROM
$(SYSDIR)/c64app.pie.o: $(SYSDIR)/c64app.c $(C64DIR)/c64.c $(C64DIR)/c64sid.c $(C64DIR)/c64psid.c $(C64DIR)/c64.h kapi.h mod_head.h
	$(CC) $(filter-out -Os,$(MODCFLAGS_PIE)) -O2 -I. -c $< -o $@
C64.ELF: $(SYSDIR)/c64app.pie.o $(LIBO_PIE) modpie.ld
	$(MODLDPIE) $(SYSDIR)/c64app.pie.o $(LIBO_PIE) -o $@
	@ls -l $@ | awk '{print "C64.ELF: " $$5 " bytes (ELF64 PIE)"}'
# lo que va a cada imagen BFS: el ELF, los ROMs libres, su licencia y los .PRG de ejemplo
# 0007: la musica de ejemplo de MIDI.APP (tools/mkmidi.py la arma) va a /MUSICA en las mismas imagenes
MIDIFILES := tools/midi/DRUNKEN.MID
tools/midi/DRUNKEN.MID: tools/mkmidi.py
	@mkdir -p tools/midi
	python3 tools/mkmidi.py $@
C64FILES := C64.ELF $(C64ROMS) $(wildcard $(C64DIR)/prg/*.PRG $(C64DIR)/prg/*.SID) $(MIDIFILES)
define C64_METER
tools/mkbfs meter $@ C64.ELF / > /dev/null && tools/mkbfs mkdir $@ /C64 && tools/mkbfs mkdir $@ /C64/ABIERTAS && \
	for f in $(C64ROMS) $(C64DIR)/roms/LICENCIA.TXT; do tools/mkbfs meter $@ $$f /C64/ABIERTAS > /dev/null; done && \
	for f in $(wildcard $(C64DIR)/prg/*.PRG $(C64DIR)/prg/*.SID); do tools/mkbfs meter $@ $$f /C64 > /dev/null; done && \
	tools/mkbfs mkdir $@ /MUSICA && for f in $(MIDIFILES); do tools/mkbfs meter $@ $$f /MUSICA > /dev/null; done
endef

# ---- PERFIL: los nombres de las funciones (kernel + modulos de /SYS en su ranura) van a la particion ----
KSYMS.TXT: kernel.elf $(filter %.APP %.SYS,$(foreach f,$(SYSFILES),$(word 2,$(subst =, ,$(f))))) tools/ksyms.py module.c
	python3 tools/ksyms.py kernel.elf $(SYSDIR) $@

DOOM.BIN: $(SYSDIR)/doom.o $(LIBO) mod.ld
	$(MODLD) --defsym=MODBASE=0x4000000 $(SYSDIR)/doom.o $(LIBO) -o $(SYSDIR)/doom.elf
	$(OBJCOPY) -O binary $(SYSDIR)/doom.elf $@
	@ls -l $@ | awk '{print "DOOM.BIN: " $$5 " bytes"}'

# ---- BN.BIN (BOS NET): la pila de red propia (e1000 + ARP/IP/UDP/ICMP/DHCP/DNS/TCP/HTTP, en C puro), modulo PCBM
#      enlazado a 0x4000000. Va en la particion junto a NET.BIN; BN.APP la carga. iPXE (NET.BIN) sigue para HTTPS. ----
tools/bn/bn.o: tools/bn/bn.c kapi.h mod_head.h tools/bn/tls.h tools/bn/crypto.h tools/bn/x509.h
	$(CC) $(filter-out -O2,$(CFLAGS)) -Os -I. -I tools/bn -c $< -o $@
tools/bn/crypto.o: tools/bn/crypto.c tools/bn/crypto.h
	$(CC) $(filter-out -O2,$(CFLAGS)) -Os -I tools/bn -c $< -o $@
tools/bn/tls.o: tools/bn/tls.c tools/bn/tls.h tools/bn/crypto.h tools/bn/x509.h
	$(CC) $(filter-out -O2,$(CFLAGS)) -Os -I tools/bn -c $< -o $@
tools/bn/x509.o: tools/bn/x509.c tools/bn/x509.h tools/bn/crypto.h
	$(CC) $(filter-out -O2,$(CFLAGS)) -Os -I tools/bn -c $< -o $@
BN.BIN: tools/bn/bn.o tools/bn/crypto.o tools/bn/tls.o tools/bn/x509.o $(LIBO) mod.ld
	$(MODLD) --defsym=MODBASE=0x4000000 tools/bn/bn.o tools/bn/crypto.o tools/bn/tls.o tools/bn/x509.o $(LIBO) -o tools/bn/bn.elf
	$(OBJCOPY) -O binary tools/bn/bn.elf $@
	@ls -l $@ | awk '{print "BN.BIN: " $$5 " bytes"}'

# ---- COSMOS: navegador con el Minimal Motor (MM) de Cosmos Browser (tools/cosmos/). Como DOOM, no cabe en /SYS:
#      COSMOS.BIN va en la particion FAT junto a NET.BIN y lo carga COSMOS.APP. El motor usa float: SSE2 como SAY ----
CMDIR := tools/cosmos
CMSRC := cosmosmm html layout urls libc cmsave
CMOBJS := $(foreach f,$(CMSRC),$(CMDIR)/$(f).o)
CMFLAGS := $(filter-out -mgeneral-regs-only -Wall -Wextra,$(CFLAGS)) -msse2 -mfpmath=sse -fno-math-errno \
           -fno-strict-aliasing -mstackrealign -D__thread= -I$(CMDIR)/inc -I$(CMDIR) -I.
$(CMDIR)/cosmosmm.o: $(CMDIR)/cosmosmm.c $(CMDIR)/cosmos.h kapi.h mod_head.h
	$(CC) $(CMFLAGS) -Wall -c $< -o $@
$(CMDIR)/cmsave.o: $(CMDIR)/cmsave.c sys/fatw.h kapi.h
	$(CC) $(CFLAGS) -Os -fno-builtin -I. -c $< -o $@
$(CMDIR)/%.o: $(CMDIR)/%.c $(CMDIR)/cosmos.h $(CMDIR)/inc/cstub.h
	$(CC) $(CMFLAGS) -w -c $< -o $@
# COSMOS.ELF: lo mismo como ELF64 PIE, para que el kernel le preste bancos en vez de clavarlo en 0x7000000.
# Las banderas del motor (SSE2) conviven con -fPIE sin problema; lo que no se lleva bien con PIE es el salto
# absoluto de BASHTERM/TINYCORE, que es otra cosa.
CMFLAGS_PIE := $(filter-out -fno-pic -fno-pie,$(CMFLAGS)) -fPIE -DMOD_ELF
CMOBJS_PIE := $(foreach f,$(CMSRC),$(CMDIR)/$(f).pie.o)
$(CMDIR)/%.pie.o: $(CMDIR)/%.c $(CMDIR)/cosmos.h kapi.h mod_head.h
	$(CC) $(CMFLAGS_PIE) -c $< -o $@
COSMOS.ELF: $(CMOBJS_PIE) modpie.ld
	$(MODLDPIE) $(CMOBJS_PIE) -o $@
	@ls -l $@ | awk '{print "COSMOS.ELF: " $$5 " bytes (ELF64 PIE)"}'

COSMOS.BIN: $(CMOBJS) mod.ld
	$(MODLD) --defsym=MODBASE=0x7000000 $(CMOBJS) -o $(CMDIR)/cosmos.elf
	$(OBJCOPY) -O binary $(CMDIR)/cosmos.elf $@
	@ls -l $@ | awk '{print "COSMOS.BIN: " $$5 " bytes"}'

# pc-basic-doom.img = PC BASIC + particion FAT16 con DOOM.BIN y el WAD (DOOM1.WAD shareware por defecto; si hay DOOM.WAD se usa)
WAD ?= $(DOOMDIR)/doom1.wad
HUB_URL ?=                      # make pc-basic-doom.img HUB_URL=https://mi-hub.onrender.com  -> HUB.CFG en la imagen
HUB_KEY ?=                      # clave para subir paquetes con PKG (2a linea de HUB.CFG; quien tenga la imagen puede subir)
pc-basic-doom.img: pc-basic.img DOOM.BIN COSMOS.BIN BN.BIN tools/mkbashimg $(WAD) $(wildcard tools/net/NET.BIN)
	tools/mkbashimg $@ pc-basic.img tools/linux/BZIMAGE tools/linux/INITRD.GZ \
	  --copy DOOM.BIN=DOOM.BIN --copy COSMOS.BIN=COSMOS.BIN --copy BN.BIN=BN.BIN --copy $(WAD)=$(shell echo $(notdir $(WAD)) | tr a-z A-Z) \
	  $$( [ -f tools/net/NET.BIN ] && echo --copy tools/net/NET.BIN=NET.BIN ) \
	  $$( [ -n "$(HUB_URL)" ] && { { echo "$(HUB_URL)"; [ -z "$(HUB_KEY)" ] || echo "$(HUB_KEY)"; } > HUB.CFG; echo --copy HUB.CFG=HUB.CFG; } ) --mib 64
	@echo "Imagen lista: $@  (QEMU: qemu-system-x86_64 -drive format=raw,file=$@,if=ide -m 128)"

tools/mkbashimg: tools/mkbashimg.c
	$(HOSTCC) -O2 -o $@ $<

# ---- la tienda: programas para el hub (PKG.APP los baja por HTTPS). Un programa = apps/NOMBRE.c -> store/NOMBRE.BIN,
#      enlazado a 0x9000000. Sube store/ a tu repo de GitHub; hub/server.py lo sirve (ver hub/README.md) ----
tools/mkreloc: tools/mkreloc.c
	$(HOSTCC) -O2 -Wall -o $@ $<

# RELOCAR: enlaza el mismo programa otra vez a 0x19000000 y deja en el .BIN la tabla de direcciones a corregir
# (tools/mkreloc). El .BIN sigue valiendo en 0x9000000 en un sistema viejo; en el nuevo va a RAM dinamica (binload.c).
# uso: $(call RELOC,salida.BIN,"comando ld sin -o y sin MODBASE")
define RELOC
	$(2) --defsym=MODBASE=0x19000000 -o $(1).hi.elf
	$(OBJCOPY) -O binary $(1).hi.elf $(1).hi
	tools/mkreloc $(1) $(1).hi $(1).tmp && mv $(1).tmp $(1)
	rm -f $(1).hi $(1).hi.elf
endef

STOREAPPS := hello demowin
define STOREAPP
store/$(shell echo $(1) | tr a-z A-Z).BIN: apps/$(1).c kapi.h mod_head.h sys/ui.h sys/wtk.h $(LIBO) mod.ld tools/mkreloc
	$(CC) $(CFLAGS) -w -I. -c apps/$(1).c -o apps/$(1).o
	$(MODLD) --defsym=MODBASE=0x9000000 apps/$(1).o $(LIBO) -o apps/$(1).elf
	$(OBJCOPY) -O binary apps/$(1).elf $$@
	$$(call RELOC,$$@,$(MODLD) apps/$(1).o $(LIBO))
endef
$(foreach a,$(STOREAPPS),$(eval $(call STOREAPP,$(a))))

# ---- libc de BASIC-OS (libc/): C estandar (stdio, stdlib, string...) para programas y para portar codigo ajeno
#      como las bibliotecas de NetSurf. -nostdinc: nada de cabeceras de Linux, solo las freestanding de GCC + las nuestras.
LIBC_INC := -nostdinc -isystem $(shell $(CC) -print-file-name=include) -I libc/include
libc/libc.o: libc/libc.c kapi.h $(wildcard libc/include/*.h libc/include/sys/*.h)
	$(CC) $(filter-out -O2,$(CFLAGS)) -Os -I. $(LIBC_INC) -c $< -o $@
# inflate.o: descompresor deflate/zlib/gzip (zlib.h). libm.o: math.h, compilada CON SSE: solo para programas que
# tambien se compilan con SSE (NetSurf, MPLAY...), no para los modulos normales (-mgeneral-regs-only).
libc/inflate.o: libc/inflate.c libc/include/zlib.h
	$(CC) $(filter-out -O2,$(CFLAGS)) -Os -I. $(LIBC_INC) -c $< -o $@
libc/libm.o: libc/libm.c libc/include/math.h
	$(CC) $(filter-out -O2 -mgeneral-regs-only,$(CFLAGS)) -O2 -I. $(LIBC_INC) -c $< -o $@
libc: libc/libc.o libc/inflate.o libc/libm.o

# programas de la tienda en C estandar, con main() de verdad (ver libc/include/bos.h): apps/NOMBRE.c -> store/NOMBRE.BIN
STORECAPPS := holac
define STORECAPP
store/$(shell echo $(1) | tr a-z A-Z).BIN: apps/$(1).c libc/libc.o kapi.h mod_head.h $(LIBO) mod.ld tools/mkreloc
	$(CC) $(filter-out -O2,$(CFLAGS)) -Os -w -I. $(LIBC_INC) -c apps/$(1).c -o apps/$(1).o
	$(MODLD) --defsym=MODBASE=0x9000000 apps/$(1).o libc/libc.o $(LIBO) -o apps/$(1).elf
	$(OBJCOPY) -O binary apps/$(1).elf $$@
	$$(call RELOC,$$@,$(MODLD) apps/$(1).o libc/libc.o $(LIBO))
endef
$(foreach a,$(STORECAPPS),$(eval $(call STORECAPP,$(a))))

store: $(foreach a,$(STOREAPPS) $(STORECAPPS),store/$(shell echo $(a) | tr a-z A-Z).BIN) store/COMETAS.BIN
# Lo que va PREINSTALADO en /APPS de las imagenes grandes (super, bfs). Por defecto: COMETAS (el ejemplo de icono
# en el escritorio) y BCC (el compilador de C del sistema: comando BCC); lo demas de la tienda se baja con PKG.
#   make super                  /APPS = COMETAS.BIN BCC.BIN
#   make super PREINST=nada     /APPS vacia
#   make super PREINST=todo     todo store/ (MRUBY, IRB, MPLAY...) y los ejemplos .RB en /HOME/BOS: para probar sin red
#                               o para subir al hub desde BOS (PKG -> S -> HD0.1:/APPS/NOMBRE.BIN)
PREINST ?= antes
STOREBUILT := $(foreach a,$(STOREAPPS) $(STORECAPPS),store/$(shell echo $(a) | tr a-z A-Z).BIN) store/COMETAS.BIN store/BCC.BIN
ifeq ($(PREINST),todo)
APPSPRE := $(sort $(STOREBUILT) $(wildcard store/*.BIN))
RUBYEJ  := $(wildcard tools/ruby/ejemplos/*.RB)
else ifeq ($(PREINST),nada)
APPSPRE :=
RUBYEJ  :=
else
APPSPRE := store/COMETAS.BIN store/BCC.BIN
RUBYEJ  :=
endif
# si cambia PREINST hay que rehacer la imagen aunque no haya cambiado ningun archivo
build-super/preinst.txt: FORCE
	@mkdir -p build-super
	@echo "$(PREINST)" | cmp -s - $@ || echo "$(PREINST)" > $@
.PHONY: FORCE
FORCE:

# BCC (BASIC-OS COMPILER C): compilador de C que escribe .BIN de la tienda. tools/bcc/bcc es la version de Linux
#   (bcc hola.c -o HOLA.BIN), tools/bcc/bccrun corre un .BIN en Linux para probar y store/BCC.BIN es el que va
#   dentro de BASIC-OS. make bcc-test compara la salida de BCC con la de gcc en tools/bcc/tests.
BCCDIR := tools/bcc
BCCSRC := $(BCCDIR)/bcc.c $(BCCDIR)/bcc_pp.c $(BCCDIR)/bcc_parse.c $(BCCDIR)/bcc_gen.c $(BCCDIR)/bcclib.h kapi.h
$(BCCDIR)/bcclib.h: $(BCCDIR)/lib/bcc.h $(BCCDIR)/lib/bcclib.c $(BCCDIR)/mklib.py
	python3 $(BCCDIR)/mklib.py $(BCCDIR)/lib/bcc.h $(BCCDIR)/lib/bcclib.c > $@
store/BCC.BIN: $(BCCDIR)/bccos.c $(BCCSRC) sys/fatw.h mod_head.h $(LIBO) mod.ld tools/mkreloc
	$(CC) $(CFLAGS) -w -I. -I$(BCCDIR) -c $(BCCDIR)/bccos.c -o $(BCCDIR)/bccos.o
	$(MODLD) --defsym=MODBASE=0x9000000 $(BCCDIR)/bccos.o $(LIBO) -o $(BCCDIR)/bccos.elf
	$(OBJCOPY) -O binary $(BCCDIR)/bccos.elf $@
	$(call RELOC,$@,$(MODLD) $(BCCDIR)/bccos.o $(LIBO))
$(BCCDIR)/bcc: $(BCCDIR)/bcc_host.c $(BCCSRC)
	$(HOSTCC) -O2 -Wall -Wno-unused-function -I. -o $@ $<
$(BCCDIR)/bccrun: $(BCCDIR)/bccrun.c kapi.h
	$(HOSTCC) -O2 -Wall -I. -o $@ $<
bcc: store/BCC.BIN $(BCCDIR)/bcc $(BCCDIR)/bccrun
bcc-test: $(BCCDIR)/bcc $(BCCDIR)/bccrun
	$(BCCDIR)/tests/run.sh
.PHONY: bcc bcc-test

# MPLAY.BIN: reproductor de video con FFmpeg (paquete opcional de la tienda). La primera vez baja y compila FFmpeg (~5 min).
# Necesita musl-gcc (Arch: pacman -S musl), nasm y git. Ver tools/mplay/.
# NetSurf, paso 1: sus bibliotecas (HTML, DOM, CSS, GIF, BMP) compiladas con nuestra libc + dos programas de prueba.
# Necesita gperf y perl. Ver tools/netsurf/build.sh.
netsurf:
	tools/netsurf/build.sh
.PHONY: netsurf
mplay:
	tools/mplay/build.sh
# PYTHON: user/bin/PYTHON.ELF (MicroPython 1.24.1 para anillo 3, con musl). Va en el repo, como BUSYBOX.ELF; esto lo
# rehace (baja MicroPython la primera vez). Los ejemplos .PY van siempre a /HOME/BOS. En BASIC: PYTHON "HOLA.PY"
PYEJ := $(wildcard tools/python/ejemplos/*.PY)
python:
	tools/python/build.sh
.PHONY: python
# SDK: el kit de desarrollo para hacer programas sin el arbol entero (build-sdk/BOS-SDK-VERSION.tar.gz). Ver tools/sdk/LEEME.md
sdk: $(LIBO) libc/libc.o libc/libm.o
	tools/mksdk.sh
.PHONY: sdk
# RUBY: store/MRUBY.BIN + store/IRB.BIN + el metapaquete store/RUBY.BIN (mruby 3.3 con el modulo BOS). Necesita
# musl-gcc, ruby y rake. Ver tools/ruby/.
ruby:
	tools/ruby/build.sh
# paquetes comprimidos (.PKG = tar.gz) para lo que pasa de 2 MB: store/MPLAY.PKG... (ver tools/mkpkg.sh)
pkgs:
	tools/mkpkg.sh --grandes
# MPLAYAV1.BIN: plugin AV1 de MPLAY (dav1d). Necesita ademas meson y ninja.
mplayav1:
	tools/mplay/av1/build.sh
.PHONY: mplay mplayav1 ruby pkgs

# NET.BIN (iPXE con HTTPS): baja iPXE de GitHub y lo compila con los parches de tools/net/overlay (~2 min). Hace falta para PKG.
# pc-basic-video.img = PC BASIC + FAT16 con un video .BVC:  make pc-basic-video.img VIDEO=salida.bvc   (ver tools/mkbvc.c)
# cliente del foro para Linux (SDL2 + SDL2_ttf; la red la hace el programa curl): tools/forosdl [https://hub] [clave]
tools/forosdl: tools/forosdl.c
	$(HOSTCC) -O2 -Wall -Wno-format-truncation -o $@ $< $$(pkg-config --cflags --libs sdl2 SDL2_ttf)

# administrar la tienda de PKG (ver, borrar y subir programas; SDL2 + SDL2_ttf + curl): tools/hubadmin [https://hub] [tienda]
tools/hubadmin: tools/hubadmin.c
	$(HOSTCC) -O2 -Wall -Wno-format-truncation -o $@ $< $$(pkg-config --cflags --libs sdl2 SDL2_ttf)

tools/mkbvc: tools/mkbvc.c
	$(HOSTCC) -O2 -o $@ $<
tools/bvcplay: tools/bvcplay.c
	$(HOSTCC) -O2 -o $@ $< $$(pkg-config --cflags --libs sdl2)
# ---- BFS (el sistema de archivos de BASIC-OS): herramienta de Linux, prueba y disco de arranque con BFS ----
#   tools/mkbfs nuevo/meter/sacar/ls/mkdir/rm/mv/info/revisar (ver tools/mkbfs.c)
#   make bfs-test       operaciones al azar + apagones simulados a media escritura, con fsck
#   make bfs            basic-os-bfs.img: disco que arranca con todo en una particion BOSFS (BFS_MB, por defecto 512)
tools/mkbfs: tools/mkbfs.c bfs.c bfs.h bosfs.c bosfs.h
	$(HOSTCC) -O2 -Wall -I. -DBFS_HOST -o $@ tools/mkbfs.c bfs.c bosfs.c
tools/bosfstest: tools/bosfstest.c bosfs.c bosfs.h
	$(HOSTCC) -O2 -Wall -I. -DBFS_HOST -DBOSFS_RO -Dbosfs_mount=ro_mount -Dbosfs_lookup=ro_lookup -Dbosfs_list=ro_list \
	    -Dbosfs_read=ro_read -Dbosfs_data_blocks=ro_data_blocks -c -o tools/bosfs_ro.o bosfs.c
	$(HOSTCC) -O2 -Wall -I. -DBFS_HOST -o $@ tools/bosfstest.c bosfs.c tools/bosfs_ro.o
bosfs-test: tools/bosfstest
	for s in 1 2 3; do tools/bosfstest $$s || exit 1; done
tools/bfstest: tools/bfstest.c bfs.c bfs.h
	$(HOSTCC) -O2 -Wall -I. -DBFS_HOST -o $@ tools/bfstest.c bfs.c
# prueba de la clave de sudo en Linux, con el mismo pw.h que usa el kernel
tools/pwtest: tools/pwtest.c pw.h sha256.h
	$(HOSTCC) -O2 -Wall -Wextra -I. -o $@ $<
pw-test: tools/pwtest
	./tools/pwtest
.PHONY: pw-test

bfs-test: tools/bfstest
	for s in 1 2 3; do tools/bfstest $$s || exit 1; done

# ---- criptografia de BN (para el TLS propio, parte 3): SHA-256, HMAC, HKDF, AES-128, AES-GCM, X25519.
#      make bn-crypto-test las prueba contra sus vectores oficiales (FIPS, RFC 4231/5869/7748, NIST GCM). ----
tools/bn/crypttest: tools/bn/crypttest.c tools/bn/crypto.c tools/bn/crypto.h
	$(HOSTCC) -O2 -I tools/bn -o $@ tools/bn/crypttest.c tools/bn/crypto.c
bn-crypto-test: tools/bn/crypttest
	tools/bn/crypttest
tools/bn/tlstest: tools/bn/tlstest.c tools/bn/tls.c tools/bn/crypto.c tools/bn/x509.c tools/bn/tls.h tools/bn/crypto.h tools/bn/x509.h
	$(HOSTCC) -O2 -I tools/bn -o $@ tools/bn/tlstest.c tools/bn/tls.c tools/bn/crypto.c tools/bn/x509.c
tools/bn/x509test: tools/bn/x509test.c tools/bn/x509.c tools/bn/crypto.c tools/bn/x509.h tools/bn/crypto.h
	$(HOSTCC) -O2 -I tools/bn -o $@ tools/bn/x509test.c tools/bn/x509.c tools/bn/crypto.c
bn-x509-test: tools/bn/x509test
	@echo "uso: tools/bn/x509test hoja.der [intermedio.der raiz.der] [host]"
bn-cert-test: tools/bn/tlstest             # certificados buenos, vencidos, futuros y falsos (necesita openssl)
	tools/bn/certtest.sh
bn-tls-test: tools/bn/tlstest
	@echo "necesita un servidor TLS 1.3 en 127.0.0.1:8443; luego: tools/bn/tlstest 127.0.0.1 8443 / raiz.der"
# ROOTS.DER: raices de confianza para BN (certs DER concatenados), sacadas de un bundle PEM (CABUNDLE).
# Se arma solo: las imagenes de abajo la piden como dependencia, asi que un "make clean && make super"
# ya no sale con un BN que conecta cifrado pero SIN poder autenticar a nadie (era el punto 6 de Nomura).
# Si la maquina no tiene el bundle, no se corta la compilacion: se avisa y BN queda como antes.
CABUNDLE ?= /etc/ssl/certs/ca-certificates.crt
ROOTS.DER:
	@python3 tools/bn/mkroots.py "$(CABUNDLE)" $@ || \
	  echo "ROOTS.DER: no pude leer $(CABUNDLE) -> BN ira cifrado pero SIN verificar. Pasa CABUNDLE=/ruta/bundle.pem"
roots: ROOTS.DER
# La version sale de version.h (un solo sitio), pero en la 0003 se publico como V1.4 con el banner diciendo
# V1.3 porque nadie la toco al etiquetar. Ahora cada imagen la dice en voz alta al construirse: si no cuadra
# con la etiqueta que vas a publicar, se ve antes de subir nada.
PCBVER := $(shell sed -n 's/^.define PCB_VERSION *"\(.*\)".*/\1/p' version.h) $(shell sed -n 's/^.define PCB_ETAPA *"\(..*\)".*/\1/p' version.h)
BFS_MB ?= 512
# Las imagenes (make bfs, super, live y boskernel) llevan BOSFS. DISK_FS=bfs: el BFS de antes (el BASIC de 32 bits lee
# los dos, pero solo escribe en BFS).
DISK_FS ?= bosfs
FSOPT := $(if $(filter bfs,$(DISK_FS)),--bfs,--bosfs)
FSNOM := $(if $(filter bfs,$(DISK_FS)),BFS,BOSFS)
basic-os-bfs.img: pc-basic.img $(C64FILES) KSYMS.TXT DOOM.BIN DOOM.ELF COSMOS.BIN COSMOS.ELF BN.BIN tools/mkbfs ROOTS.DER $(wildcard tools/deskart/FONDOS/*) $(WAD) $(wildcard tools/net/NET.BIN) $(APPSPRE) $(RUBYEJ) build-super/preinst.txt
	@echo "   BASIC-OS $(PCBVER)  ->  $@   (version.h; que cuadre con la etiqueta del release)"
	rm -f $@
	tools/mkbfs nuevo $@ $(BFS_MB) --arranque pc-basic.img --etiqueta "Boot Disk $(FSNOM)" $(FSOPT)
	for f in DOOM.BIN DOOM.ELF COSMOS.BIN COSMOS.ELF BN.BIN $(WAD) tools/linux/BZIMAGE tools/linux/INITRD.GZ; do tools/mkbfs meter $@ $$f / > /dev/null; done
	$(C64_METER)
	tools/mkbfs meter $@ KSYMS.TXT / > /dev/null
	[ ! -f ROOTS.DER ] || tools/mkbfs meter $@ ROOTS.DER / > /dev/null
	tools/mkbfs mv $@ /$(notdir $(WAD)) /$(shell echo $(notdir $(WAD)) | tr a-z A-Z)
	[ ! -f tools/net/NET.BIN ] || tools/mkbfs meter $@ tools/net/NET.BIN / > /dev/null
	[ -z "$(HUB_URL)" ] || { { echo "$(HUB_URL)"; [ -z "$(HUB_KEY)" ] || echo "$(HUB_KEY)"; } > HUB.CFG; tools/mkbfs meter $@ HUB.CFG / > /dev/null; }
	printf 'BASIC-OS File Punther for Boot USB\n' > THEPUNTER.TXT && tools/mkbfs meter $@ THEPUNTER.TXT / > /dev/null
	tools/mkbfs mkdir $@ /APPS$(foreach f,$(APPSPRE), && tools/mkbfs meter $@ $(f) /APPS > /dev/null)
	tools/mkbfs mkdir $@ /VIDEOS
	tools/mkbfs mkdir $@ /FONDOS && for f in tools/deskart/FONDOS/*; do tools/mkbfs meter $@ $$f /FONDOS > /dev/null; done
	tools/mkbfs mkdir $@ /BIN && for f in $(wildcard user/bin/*.ELF); do tools/mkbfs meter $@ $$f /BIN > /dev/null; done
	tools/mkbfs mkdir $@ /ETC && tools/mkbfs meter $@ user/etc/PASSWD /ETC > /dev/null && tools/mkbfs meter $@ user/etc/GROUP /ETC > /dev/null
	tools/mkbfs mkdir $@ /HOME && tools/mkbfs mkdir $@ /HOME/BOS && tools/mkbfs mkdir $@ /TMP && tools/mkbfs mkdir $@ /DESKTOP
	$(if $(RUBYEJ),$(foreach f,$(RUBYEJ),tools/mkbfs meter $@ $(f) /HOME/BOS > /dev/null &&) true)
	tools/mkbfs revisar $@
	@echo "Imagen lista: $@  (QEMU: qemu-system-x86_64 -drive format=raw,file=$@ -m 512 -nic user,model=e1000)"
bfs: basic-os-bfs.img
# make bosfs: el mismo disco, con otro nombre: basic-os-bosfs.img (no toca basic-os-bfs.img)
bosfs:
	[ ! -f basic-os-bfs.img ] || mv -f basic-os-bfs.img .bfs-antes.img
	$(MAKE) DISK_FS=bosfs basic-os-bfs.img && mv -f basic-os-bfs.img basic-os-bosfs.img
	[ ! -f .bfs-antes.img ] || mv -f .bfs-antes.img basic-os-bfs.img
	@echo "Imagen lista: basic-os-bosfs.img"

# make videos VIDEOS=carpeta: cada video de la carpeta sale en videos/ como NOMBRE.BVC (PLAY), NOMBRE.MP4 (MPLAY) y
# NOMBRE.TXT (titulo) para la pagina de videos del hub: se copia a la carpeta videos/ del repo. BVCOPTS = opciones de mkbvc.
# ---- ISO live (CD de 700 MB) ----
# El sistema + DOOM + COSMOS + la red + INSTALL; lo demas se baja con PKG. Arranca con emulacion de DISCO DURO de
# El Torito: la BIOS presenta la imagen como la unidad 0x80, y el kernel la copia ENTERA a RAM (blk_live) para que
# se pueda escribir. Nada se guarda al apagar; INSTALL la pasa a un disco. Necesita xorriso (Arch: libisoburn).
LIVE_MB ?= 160
LIVEDIR := build-live
$(LIVEDIR)/BASICOS.IMG: pc-basic.img $(C64FILES) KSYMS.TXT DOOM.BIN DOOM.ELF COSMOS.BIN COSMOS.ELF BN.BIN tools/mkbfs ROOTS.DER $(WAD) $(wildcard tools/net/NET.BIN) $(APPSPRE) $(wildcard user/bin/*.ELF) Makefile
	@echo "   BASIC-OS $(PCBVER) live  ->  $@"
	mkdir -p $(LIVEDIR)
	rm -f $@
	tools/mkbfs nuevo $@ $(LIVE_MB) --arranque pc-basic.img --etiqueta "BASIC-OS Live" $(FSOPT)
	for f in DOOM.BIN DOOM.ELF COSMOS.BIN COSMOS.ELF BN.BIN $(WAD); do tools/mkbfs meter $@ $$f / > /dev/null; done
	$(C64_METER)
	tools/mkbfs meter $@ KSYMS.TXT / > /dev/null
	[ ! -f ROOTS.DER ] || tools/mkbfs meter $@ ROOTS.DER / > /dev/null
	tools/mkbfs mv $@ /$(notdir $(WAD)) /$(shell echo $(notdir $(WAD)) | tr a-z A-Z)
	[ ! -f tools/net/NET.BIN ] || tools/mkbfs meter $@ tools/net/NET.BIN / > /dev/null
	[ -z "$(HUB_URL)" ] || { { echo "$(HUB_URL)"; [ -z "$(HUB_KEY)" ] || echo "$(HUB_KEY)"; } > HUB.CFG; tools/mkbfs meter $@ HUB.CFG / > /dev/null; }
	tools/mkbfs mkdir $@ /APPS$(foreach f,$(APPSPRE), && tools/mkbfs meter $@ $(f) /APPS > /dev/null)
	tools/mkbfs mkdir $@ /BIN && for f in $(wildcard user/bin/*.ELF); do tools/mkbfs meter $@ $$f /BIN > /dev/null; done
	tools/mkbfs mkdir $@ /ETC && tools/mkbfs meter $@ user/etc/PASSWD /ETC > /dev/null && tools/mkbfs meter $@ user/etc/GROUP /ETC > /dev/null
	tools/mkbfs mkdir $@ /HOME && tools/mkbfs mkdir $@ /HOME/BOS && tools/mkbfs mkdir $@ /TMP && tools/mkbfs mkdir $@ /DESKTOP && tools/mkbfs mkdir $@ /VIDEOS
	tools/mkbfs revisar $@
basicos-live.iso: $(LIVEDIR)/BASICOS.IMG
	@command -v xorriso > /dev/null || { echo "falta xorriso (Arch: sudo pacman -S libisoburn; Debian: apt install xorriso)"; exit 1; }
	rm -rf $(LIVEDIR)/iso && mkdir -p $(LIVEDIR)/iso
	cp $(LIVEDIR)/BASICOS.IMG $(LIVEDIR)/iso/
	printf 'BASIC-OS %s live\r\nArranca desde el CD; el sistema corre en RAM. INSTALL lo pasa a un disco.\r\n' "$(PCBVER)" > $(LIVEDIR)/iso/LEEME.TXT
	xorriso -as mkisofs -quiet -V "BASICOS_LIVE" -o $@ -b BASICOS.IMG -hard-disk-boot -c BOOT.CAT $(LIVEDIR)/iso
	@T=$$(stat -c %s $@); echo "ISO lista: $@ ($$(( T / 1048576 )) MB)  QEMU: qemu-system-x86_64 -machine pc -enable-kvm -smp 2 -m 4096 -cdrom $@ -device e1000,netdev=n0 -netdev user,id=n0 -device intel-hda -device hda-duplex -vga virtio"; \
	  [ $$T -le 734003200 ] || echo "OJO: pasa de 700 MB y no cabe en un CD"
live: basicos-live.iso

VIDEOS  ?= ../video-prueba
BVCOPTS ?=
videos: tools/mkbvc tools/videos.py
	python3 tools/videos.py "$(VIDEOS)" videos $(BVCOPTS)

pc-basic-video.img: pc-basic.img COSMOS.BIN BN.BIN tools/mkbashimg $(VIDEO)
	tools/mkbashimg $@ pc-basic.img tools/linux/BZIMAGE tools/linux/INITRD.GZ --copy $(VIDEO)=$(shell echo $(notdir $(VIDEO)) | tr a-z A-Z) --copy COSMOS.BIN=COSMOS.BIN \
	  $$( [ -f tools/net/NET.BIN ] && echo --copy tools/net/NET.BIN=NET.BIN ) --mib $$(( ( $$(stat -c %s $(VIDEO)) / 1048576 ) + 24 ))
	@echo "Imagen lista: $@  (QEMU: qemu-system-x86_64 -drive format=raw,file=$@,if=ide -m 512 ...; en BASIC: PLAY \"$(shell echo $(notdir $(VIDEO)) | tr a-z A-Z)\")"

net:
	sh tools/net/build.sh

# ---- bas2bin: compilador de .BAS a .BIN (modulo de la tienda). Runtimes embebidos + herramienta de Linux.
#      Dentro del sistema esta en PKG (tecla C). En la version de 32 bits solo existe el modo empaquetador. ----
B2B := tools/bas2bin
B2BRT := $(B2B)/rt_pack.bin $(if $(filter 32,$(ARCH)),,$(B2B)/rt_native.bin)
$(B2B)/rt_%.o: $(B2B)/rt_%.c kapi.h mod_head.h $(B2B)/b2b.h
	$(CC) $(filter-out -O2,$(CFLAGS)) -Os -I. -c $< -o $@
# cada runtime se enlaza dos veces (0x9000000 y 0x19000000): bin2h.py saca de la diferencia donde estan sus direcciones
# y bas2bin las pone en la tabla RLOC del .BIN, que asi es reubicable (va a sus propios bancos, no a la zona fija)
$(B2B)/rt_%.bin: $(B2B)/rt_%.o $(LIBO) mod.ld
	$(MODLD) --defsym=MODBASE=0x9000000 $< $(LIBO) -o $(B2B)/rt_$*.elf
	$(OBJCOPY) -O binary $(B2B)/rt_$*.elf $@
$(B2B)/rt_%.hi.bin: $(B2B)/rt_%.o $(LIBO) mod.ld
	$(MODLD) --defsym=MODBASE=0x19000000 $< $(LIBO) -o $(B2B)/rt_$*.hi.elf
	$(OBJCOPY) -O binary $(B2B)/rt_$*.hi.elf $@
$(B2B)/b2b_blobs.h: $(B2BRT) $(B2BRT:.bin=.hi.bin) $(B2B)/bin2h.py
	python3 $(B2B)/bin2h.py $@ $(B2BRT)
$(B2B)/bas2bin: $(B2B)/main.c $(B2B)/b2b.c $(B2B)/b2b.h $(B2B)/b2b_blobs.h
	$(HOSTCC) -O2 -Wall -I. -o $@ $(B2B)/main.c
$(SYSDIR)/pkg.o $(SYSDIR)/pkg.pie.o: $(B2B)/b2b.c $(B2B)/b2b.h $(B2B)/b2b_blobs.h
bas2bin: $(B2B)/bas2bin

# ---- BMG (BASIC-OS Motor Game): juegos de ejemplo en BASIC (tools/bmg/*.bas) -> store/ con icono de escritorio.
#      Van empaquetados (-p): todo el BASIC y corren tambien en 32 bits. ----
store/COMETAS.BIN: tools/bmg/cometas.bas $(B2B)/bas2bin
	$(B2B)/bas2bin -p $< $@
juegos: store/COMETAS.BIN

# ---- super-basicos.img: menu de arranque + PC BASIC 64 + PC BASIC 32 + una particion compartida (BOSFS, BFS o FAT16) ----
SUPERDIR := tools/super
$(SUPERDIR)/hook.bin: $(SUPERDIR)/hook.asm
	$(NASM) -f bin $< -o $@
$(SUPERDIR)/super.bin: $(SUPERDIR)/super.asm $(SUPERDIR)/hook.bin
	cd $(SUPERDIR) && nasm -f bin super.asm -o super.bin
# la particion lleva todo: DOOM + WAD, el video si existe, NET.BIN si existe y Linux.
# SUPER_FS=bfs (por defecto): la particion es BOSFS, o BFS con DISK_FS=bfs (tipo 0xB0). SUPER_FS=fat: FAT16 como antes (Linux/BASHTERM la puede
# montar en /mnt; con BOSFS o BFS, BASHTERM arranca igual pero no ve esos archivos).
SUPER_FS ?= bfs
# MB de la particion (se usan ~12): 512 sobra
SUPER_BASE ?= 512
SUPER_MB  = $$(( $(SUPER_BASE) + $(if $(wildcard $(VIDEO)),$$(stat -c %s $(VIDEO)) / 1048576,0) ))
ifeq ($(SUPER_FS),bfs)
build-super/completo64.img: pc-basic.img $(C64FILES) KSYMS.TXT DOOM.BIN DOOM.ELF COSMOS.BIN COSMOS.ELF BN.BIN tools/mkbfs ROOTS.DER $(wildcard tools/deskart/FONDOS/*) $(WAD) $(wildcard $(VIDEO)) $(wildcard tools/net/NET.BIN) $(APPSPRE) $(RUBYEJ) $(PYEJ) $(wildcard user/bin/*.ELF) build-super/preinst.txt user/bin/BASIC3.ELF Makefile
	@echo "   BASIC-OS $(PCBVER)  ->  $@   (version.h; que cuadre con la etiqueta del release)"
	mkdir -p build-super
	rm -f $@
	tools/mkbfs nuevo $@ $(SUPER_MB) --arranque pc-basic.img --etiqueta "Boot Disk $(FSNOM)" $(FSOPT)
	for f in DOOM.BIN DOOM.ELF COSMOS.BIN COSMOS.ELF BN.BIN $(WAD) tools/linux/BZIMAGE tools/linux/INITRD.GZ $(wildcard $(VIDEO)); do tools/mkbfs meter $@ $$f / > /dev/null; done
	$(C64_METER)
	tools/mkbfs meter $@ KSYMS.TXT / > /dev/null
	[ ! -f ROOTS.DER ] || tools/mkbfs meter $@ ROOTS.DER / > /dev/null
	tools/mkbfs mv $@ /$(notdir $(WAD)) /$(shell echo $(notdir $(WAD)) | tr a-z A-Z)
	$(if $(wildcard $(VIDEO)),tools/mkbfs mv $@ /$(notdir $(VIDEO)) /$(shell echo $(notdir $(VIDEO)) | tr a-z A-Z))
	[ ! -f tools/net/NET.BIN ] || tools/mkbfs meter $@ tools/net/NET.BIN / > /dev/null
	[ -z "$(HUB_URL)" ] || { { echo "$(HUB_URL)"; [ -z "$(HUB_KEY)" ] || echo "$(HUB_KEY)"; } > HUB.CFG; tools/mkbfs meter $@ HUB.CFG / > /dev/null; }
	printf 'BASIC-OS File Punther for Boot USB\n' > THEPUNTER.TXT && tools/mkbfs meter $@ THEPUNTER.TXT / > /dev/null
	tools/mkbfs mkdir $@ /APPS$(foreach f,$(APPSPRE), && tools/mkbfs meter $@ $(f) /APPS > /dev/null)
	tools/mkbfs mkdir $@ /VIDEOS
	tools/mkbfs mkdir $@ /FONDOS && for f in tools/deskart/FONDOS/*; do tools/mkbfs meter $@ $$f /FONDOS > /dev/null; done
	tools/mkbfs mkdir $@ /BIN && for f in $(wildcard user/bin/*.ELF); do tools/mkbfs meter $@ $$f /BIN > /dev/null; done
	tools/mkbfs mkdir $@ /ETC && tools/mkbfs meter $@ user/etc/PASSWD /ETC > /dev/null && tools/mkbfs meter $@ user/etc/GROUP /ETC > /dev/null
	tools/mkbfs mkdir $@ /HOME && tools/mkbfs mkdir $@ /HOME/BOS && tools/mkbfs mkdir $@ /TMP && tools/mkbfs mkdir $@ /DESKTOP
	$(if $(RUBYEJ),$(foreach f,$(RUBYEJ),tools/mkbfs meter $@ $(f) /HOME/BOS > /dev/null &&) true)
	$(foreach f,$(PYEJ),tools/mkbfs meter $@ $(f) /HOME/BOS > /dev/null &&) true
	tools/mkbfs revisar $@
else
build-super/completo64.img: pc-basic.img DOOM.BIN COSMOS.BIN BN.BIN tools/mkbashimg $(WAD) $(wildcard $(VIDEO)) $(wildcard tools/net/NET.BIN) Makefile
	mkdir -p build-super
	tools/mkbashimg $@ pc-basic.img tools/linux/BZIMAGE tools/linux/INITRD.GZ \
	  --copy DOOM.BIN=DOOM.BIN --copy COSMOS.BIN=COSMOS.BIN --copy BN.BIN=BN.BIN --copy $(WAD)=$(shell echo $(notdir $(WAD)) | tr a-z A-Z) \
	  $(if $(wildcard $(VIDEO)),--copy $(VIDEO)=$(shell echo $(notdir $(VIDEO)) | tr a-z A-Z)) \
	  $$( [ -f tools/net/NET.BIN ] && echo --copy tools/net/NET.BIN=NET.BIN ) \
	  $$( [ -n "$(HUB_URL)" ] && { { echo "$(HUB_URL)"; [ -z "$(HUB_KEY)" ] || echo "$(HUB_KEY)"; } > HUB.CFG; echo --copy HUB.CFG=HUB.CFG; } ) \
	  --mib $(SUPER_MB)
endif
super-basicos.img: build-super/completo64.img pc-basic32.img $(SUPERDIR)/super.bin $(SUPERDIR)/mksuper.py
	python3 $(SUPERDIR)/mksuper.py $@ $(SUPERDIR)/super.bin build-super/completo64.img pc-basic32.img
	@$(if $(wildcard $(VIDEO)),,echo "(sin video: no existe $(VIDEO); usa make super VIDEO=archivo.bvc)")
	@echo "Imagen lista: $@  (cosvm: ./cosvm super-basicos.img   QEMU: qemu-system-x86_64 -machine pc -enable-kvm -smp 2 -m 4096 -drive file=$@,format=raw,if=ide,index=0 -device e1000,netdev=n0 -netdev user,id=n0 -device intel-hda -device hda-duplex -vga virtio -boot c)"
super: super-basicos.img

# ---- BOS Kernel: el kernel SOLO (sin el BASIC de ring 0). Al arrancar lanza init en ring 3 (BASIC3.ELF, o lo que diga
# /ETC/INIT), como Linux. bos-kernel.img = arranque + kernel minimo + /SYS con BN.APP + particion BOSFS con /BIN, /ETC y
# /HOME. El BOS completo (con BASIC en el kernel, escritorio, DOOM, COSMOS...) sigue siendo super-basicos.img.
MINIDIR  := build-mini
MINIOBJS := entry.o $(addprefix $(MINIDIR)/,$(filter-out entry.o basic.o store.o,$(OBJS)) nobasic.o)
$(MINIDIR)/%.o: %.c kernel.h basic.h store.h fs.h kapi.h audio.h cd.h sys.h module.h bfs.h bosfs.h ext4.h version.h
	@mkdir -p $(MINIDIR)
	$(CC) $(CFLAGS) -Os -DBOS_MINI -I. -c $< -o $@
$(MINIDIR)/kernel.bin: $(MINIOBJS) linker.ld
	$(LD) $(LDFLAGS) $(MINIOBJS) -o $(MINIDIR)/kernel.elf
	$(OBJCOPY) -O binary $(MINIDIR)/kernel.elf $@
	@echo "BOS Kernel: $$(stat -c %s $@) bytes (el BOS completo: $$(stat -c %s kernel.bin 2>/dev/null || echo ?))"
$(MINIDIR)/boot.img: boot.bin stage2.bin $(MINIDIR)/kernel.bin $(SYSDIR)/BN.APP tools/mksys.py
	dd if=/dev/zero of=$@ bs=512 count=2880 status=none
	dd if=boot.bin of=$@ conv=notrunc status=none
	dd if=stage2.bin of=$@ bs=512 seek=1 conv=notrunc status=none
	dd if=$(MINIDIR)/kernel.bin of=$@ bs=512 seek=5 conv=notrunc status=none
	python3 tools/mksys.py $(MKSYSL) $@ BN.APP=$(SYSDIR)/BN.APP
bos-kernel.img: $(MINIDIR)/boot.img BN.BIN tools/mkbfs ROOTS.DER $(wildcard user/bin/*.ELF) user/etc/PASSWD user/etc/GROUP
	@echo "   BASIC-OS $(PCBVER)  ->  $@   (version.h; que cuadre con la etiqueta del release)"
	rm -f $@
	tools/mkbfs nuevo $@ 64 --arranque $(MINIDIR)/boot.img --etiqueta "BOS Kernel" $(FSOPT)
	tools/mkbfs meter $@ BN.BIN / > /dev/null
	[ ! -f ROOTS.DER ] || tools/mkbfs meter $@ ROOTS.DER / > /dev/null
	tools/mkbfs mkdir $@ /BIN && for f in $(wildcard user/bin/*.ELF); do tools/mkbfs meter $@ $$f /BIN > /dev/null; done
	tools/mkbfs mkdir $@ /ETC && tools/mkbfs meter $@ user/etc/PASSWD /ETC > /dev/null && tools/mkbfs meter $@ user/etc/GROUP /ETC > /dev/null
	tools/mkbfs mkdir $@ /HOME && tools/mkbfs mkdir $@ /HOME/BOS && tools/mkbfs mkdir $@ /TMP && tools/mkbfs mkdir $@ /DESKTOP && tools/mkbfs mkdir $@ /APPS
	tools/mkbfs revisar $@
	@echo "Imagen lista: $@  (QEMU: qemu-system-x86_64 -drive format=raw,file=$@ -m 512 -nic user,model=e1000)"
boskernel: bos-kernel.img
.PHONY: boskernel

# variante de 32 bits: mismo codigo, compilado con -m32 en build32/ (no pisa los .o de 64 bits) -> pc-basic32.img
# solo se rehace si cambia algun archivo fuente
SRC32 := $(wildcard *.c *.h *.asm *.ld *.py sys/*.c sys/*.h sys/*.bas tools/*.py icons/*) Makefile
32: pc-basic32.img
pc-basic32.img: $(SRC32)
	rm -rf build32 && mkdir build32
	tar cf - --exclude='*.o' --exclude='*.elf' --exclude='*.bin' --exclude='*.APP' --exclude='*.SYS' --exclude='*.img' \
	    --exclude='./build32' --exclude='./pc-basic' --exclude='./tools/linux' --exclude='./tools/net' --exclude='./tools/doom' --exclude='./DOOM.BIN' . | tar xf - -C build32
	@echo "  MAKE    build32 (32 bits)"
	$(MAKE) -C build32 ARCH=32 pc-basic.img
	cp build32/pc-basic.img pc-basic32.img
	@echo "Imagen lista: pc-basic32.img  (QEMU: qemu-system-i386 -drive format=raw,file=pc-basic32.img,if=floppy; web: v86)"

run32: 32
	qemu-system-i386 -drive format=raw,file=pc-basic32.img,if=floppy

run: pc-basic.img
	qemu-system-x86_64 -drive format=raw,file=pc-basic.img,if=floppy

test:
	$(MAKE) -C test test

clean:
	rm -rf build32 build-mini bos-kernel.img pc-basic32.img build-super super-basicos.img $(SUPERDIR)/*.bin
	rm -f tools/mkbashimg tools/mkbvc tools/bvcplay tools/mkbfs tools/bfstest tools/bosfstest tools/bosfs_ro.o basic-os-bosfs.img tools/bn/crypttest tools/bn/tlstest tools/bn/x509test basic-os-bfs.img BN.BIN DOOM.ELF COSMOS.ELF C64.ELF KSYMS.TXT ROOTS.DER tools/bn/bn.o tools/bn/crypto.o tools/bn/tls.o tools/bn/x509.o tools/bn/bn.elf
	rm -f $(CMDIR)/*.o $(CMDIR)/cosmos.elf COSMOS.BIN
	rm -f $(B2B)/*.o $(B2B)/*.elf $(B2B)/*.bin $(B2B)/b2b_blobs.h $(B2B)/bas2bin
	rm -f *.o *.elf *.bin pc-basic.img pc-basic-doom.img $(SYSDIR)/*.o $(SYSDIR)/*.elf $(SYSDIR)/*.SYS $(SYSDIR)/*.APP apps/*.o apps/*.elf
	$(MAKE) -C test clean

.PHONY: all 64 32 doom video videos bfs bfs-test bosfs bosfs-test bn-crypto-test bn-tls-test bn-x509-test roots super bas2bin juegos run run32 test clean store net
