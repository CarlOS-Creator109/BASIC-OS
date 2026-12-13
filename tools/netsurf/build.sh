#!/bin/bash
# tools/netsurf/build.sh - NetSurf para BASIC-OS (make netsurf).
#
# 1. Baja netsurf-all-3.11 y le aplica tools/netsurf/patches/ (curl opcional de verdad, config.h de BASIC-OS).
# 2. Compila bibliotecas y navegador en Linux: eso genera los .c que salen de perl/gperf y dice con que opciones se
#    compila cada archivo.
# 3. Vuelve a compilar esas mismas fuentes con la libc de BASIC-OS (-nostdinc + libc/include) y enlaza:
#      store/NETSURF.BIN       (descargas: bos_download.c) el navegador, con sus recursos dentro (Messages, CSS, welcome.html...) y su icono:
#                              en la carpeta APPS sale en el escritorio y abre en ventana; se puede subir con PKG
#      store/NSDUMP.BIN, NSCSS.BIN, TEST.HTM   pruebas sueltas de libdom/hubbub y libcss
# http/https por BN (bos_fetch.c), PNG/JPEG con stb_image (bos_image.c), GIF/BMP con libnsgif/libnsbmp. JavaScript con Duktape (nsgenbind genera el DOM). Fuente interna de NetSurf.
# Necesita: gcc, make, perl, gperf, curl, patch, flex, bison, m4  (Arch: sudo pacman -S --needed gperf perl curl patch)
set -e
cd "$(dirname "$0")/../.."
PB=$(pwd)
W=$PB/tools/netsurf/work
VER=3.11
mkdir -p "$W"
for t in gperf perl curl make gcc patch; do command -v $t >/dev/null || { echo "falta $t (Arch: sudo pacman -S --needed $t)"; exit 1; }; done
make libc   # siempre: si la libc cambio hay que recompilarla

NS=$W/netsurf-all-$VER
H=$W/host
TGZ=$W/netsurf-all-$VER.tar.gz                       # se guarda: rehacer las fuentes no vuelve a bajar nada
# solo estos parches (si quedo uno viejo en la carpeta, se ignora)
PARCHES="01-fetch-bos.diff 02-config-basic-os.diff 03-image-bos.diff 04-teclas-bos.diff 05-js-descargas.diff"
SUMA=$(cd tools/netsurf/patches && cat $PARCHES | cksum | cut -d' ' -f1)
if [ "$(cat "$NS/.parches-basic-os" 2>/dev/null)" != "$SUMA" ]; then
    # fuentes sin parchear, con otros parches o a medias: siempre se parte de fuentes limpias
    if [ ! -f "$TGZ" ]; then
        echo "== bajando netsurf-all-$VER"
        curl -fL -o "$TGZ.part" https://download.netsurf-browser.org/netsurf/releases/source-full/netsurf-all-$VER.tar.gz
        mv "$TGZ.part" "$TGZ"
    fi
    echo "== fuentes limpias de NetSurf + parches de BASIC-OS"
    rm -rf "$NS" "$H"
    tar xzf "$TGZ" -C "$W"
    for p in $PARCHES; do
        patch --batch --forward -d "$NS" -p1 < "tools/netsurf/patches/$p" || { echo "el parche $p no entra en netsurf-all-$VER"; exit 1; }
    done
    echo "$SUMA" > "$NS/.parches-basic-os"
fi

LIBS="libwapcaplet libparserutils libhubbub libcss libdom libnsutils libnsgif libnsbmp libnspsl libutf8proc libnsfb"
echo "== compilando en Linux (genera fuentes)"
make -C "$NS/buildsystem" install PREFIX="$H" >/dev/null
export PKG_CONFIG_PATH=$H/lib/pkgconfig
for l in $LIBS; do
    make -C "$NS/$l" install PREFIX="$H" NSSHARED="$H/share/netsurf-buildsystem" WARNFLAGS=-w \
        NSFB_SDL_AVAILABLE=no NSFB_XCB_AVAILABLE=no NSFB_VNC_AVAILABLE=no NSFB_WLD_AVAILABLE=no \
        > "$W/host_$l.log" 2>&1 || { echo "fallo $l en Linux:"; grep -m5 -E "error|Error" "$W/host_$l.log"; exit 1; }
done
export PATH=$H/bin:$PATH      # nsgenbind: genera el pegamento DOM <-> JavaScript
make -C "$NS/nsgenbind" install PREFIX="$H" > "$W/host_nsgenbind.log" 2>&1 || { echo "fallo nsgenbind (necesita flex y bison)"; exit 1; }
NSOPT="TARGET=framebuffer NETSURF_FB_FRONTEND=ram NETSURF_USE_CURL=NO NETSURF_USE_OPENSSL=NO NETSURF_USE_JPEG=NO
 NETSURF_USE_PNG=NO NETSURF_USE_WEBP=NO NETSURF_USE_JPEGXL=NO NETSURF_USE_DUKTAPE=YES NETSURF_USE_LIBICONV_PLUG=YES
 NETSURF_USE_NSLOG=NO NETSURF_USE_NSSVG=NO NETSURF_USE_ROSPRITE=NO PREFIX=$H NSSHARED=$H/share/netsurf-buildsystem"
make -C "$NS/netsurf" $NSOPT WARNFLAGS=-w -j"$(nproc)" > "$W/host_netsurf.log" 2>&1 || { echo "fallo NetSurf en Linux:"; grep -m5 -E "error|Error" "$W/host_netsurf.log"; exit 1; }
make -C "$NS/netsurf" $NSOPT -n -B Q= 2>/dev/null | grep -E " -c " > "$W/cc_cmds.txt"

CF="-std=gnu17 -m64 -ffreestanding -fno-pic -fno-pie -fno-stack-protector -fno-builtin -fno-asynchronous-unwind-tables
    -fcf-protection=none -mno-red-zone -mcmodel=small -Os -w -nostdinc -isystem $(gcc -print-file-name=include)
    -I $PB/libc/include -I $PB -I $H/include -include $PB/tools/netsurf/nsdefs.h -D__BASIC_OS__
    -Werror=implicit-function-declaration -Werror=incompatible-pointer-types -Werror=int-conversion -Werror=implicit-int"
CFNOSSE="$CF -mgeneral-regs-only"      # bibliotecas que no usan coma flotante: sirven tambien para modulos normales

echo "== compilando para BASIC-OS"
rm -rf "$W/obj"; mkdir -p "$W/obj"
cc_lib() {   # cc_lib BIBLIOTECA "banderas" archivos...
    local l=$1 fl=$2 ok=0 B; shift 2
    cd "$NS/$l"; B=$(ls -d build-*release-lib-static 2>/dev/null | head -1)
    for f in "$@"; do
        if gcc $fl -I include -I src -I . ${B:+-I $B -I $B/src} -c $f -o "$W/obj/${l}_$(echo $f | tr / _).o" 2>>"$W/bos_$l.log"; then ok=$((ok+1)); else echo "FALLA $l/$f"; exit 1; fi
    done
    echo "   $l: $ok archivos"; cd "$PB"
}
fuentes() { cd "$NS/$1"; find src bindings -name '*.c' 2>/dev/null | grep -v test | grep -v css_property_parser_gen | grep -v bindings/xml; cd "$PB"; }
for l in libwapcaplet libparserutils libhubbub libcss libdom libnsutils libnsgif libnsbmp libnspsl; do
    cc_lib $l "$CFNOSSE" $(fuentes $l)
done
cc_lib libutf8proc "$CFNOSSE -I include/libutf8proc -DUTF8PROC_EXPORTS" src/utf8proc.c
cc_lib libnsfb "$CF" src/libnsfb.c src/dump.c src/cursor.c src/palette.c src/plot/api.c src/plot/util.c src/plot/generic.c \
    src/plot/32bpp-xrgb8888.c src/plot/32bpp-xbgr8888.c src/plot/16bpp.c src/plot/8bpp.c src/surface/surface.c \
    src/surface/ram.c

# el navegador: los mismos comandos que uso make en Linux, con nuestro compilador y rutas de BASIC-OS
mkdir -p "$W/obj/netsurf"; ok=0
cd "$NS/netsurf"
while IFS= read -r line; do
    src=${line##* -c }
    cmd=$(echo "$line" | sed -e "s#^cc #gcc $(echo $CF) #" -e 's# -O2 # #' -e 's# -g # #' -e 's# -std=c99 # #' \
        -e "s#-o build/Linux-framebuffer/#-o $W/obj/netsurf/#" \
        -e "s#'-DNETSURF_FB_RESPATH=[^']*'#'-DNETSURF_FB_RESPATH=\"/NETSURF\"'#" \
        -e "s#'-DNETSURF_FB_FONTPATH=[^']*'#'-DNETSURF_FB_FONTPATH=\"/NETSURF/fonts\"'#")
    case "$src" in frontends/framebuffer/gui.c) cmd="$cmd -Dmain=ns_main";; esac
    case "$src" in *duktape*) cmd="$cmd -U__linux__ -U__linux -Ulinux -U__unix__ -U__unix -U__gnu_linux__";; esac   # Duktape: plataforma generica
    if eval "$cmd" >> "$W/bos_netsurf.log" 2>&1; then ok=$((ok+1)); else echo "FALLA netsurf/$src"; exit 1; fi
done < "$W/cc_cmds.txt"
cd "$PB"
echo "   netsurf: $ok archivos"
gcc $CF -I "$NS/libnsfb/include" -I "$NS/libnsfb/src" -c tools/netsurf/bos_surface.c -o "$W/obj/bos_surface.o"
gcc $CF -c tools/netsurf/bos_main.c -o "$W/obj/bos_main.o"
gcc $CF -I "$NS/netsurf" -I "$NS/netsurf/include" -I "$NS/netsurf/frontends" -I tools/bn -c tools/netsurf/bos_fetch.c -o "$W/obj/bos_fetch.o"
gcc $CF -I "$NS/netsurf" -I "$NS/netsurf/include" -I "$NS/netsurf/content/handlers" -I "$NS/netsurf/frontends" \
    -I tools/netsurf -c tools/netsurf/bos_image.c -o "$W/obj/bos_image.o"
gcc $CF -I "$NS/netsurf" -I "$NS/netsurf/include" -I "$NS/netsurf/frontends" -c tools/netsurf/bos_download.c -o "$W/obj/bos_download.o"

# recursos dentro del .BIN: (u16 largo del nombre, nombre, u32 largo, datos) por archivo, todo en gzip
R=$NS/netsurf/frontends/framebuffer/res
( cd "$R" && perl -e 'for $f (@ARGV) { open(F, "<:raw", $f) or die "$f"; local $/; $d = <F>; close F;
    $n = "/NETSURF/$f"; print pack("v", length $n), $n, pack("V", length $d), $d; }' \
    Messages adblock.css credits.html default.css internal.css licence.html quirks.css welcome.html netsurf.png favicon.png ) \
    | gzip -9n > "$W/nsres.gz"
( cd "$W" && objcopy -I binary -O elf64-x86-64 -B i386:x86-64 --rename-section .data=.rodata,alloc,load,readonly,data,contents nsres.gz nsres.o )
echo "   recursos: $(stat -c %s "$W/nsres.gz") bytes comprimidos"

ld -r -o tools/netsurf/NSLIBS.o "$W"/obj/lib{wapcaplet,parserutils,hubbub,css,dom,nsutils,nsgif,nsbmp}_*.o
LIBCO="libc/libc.o libc/inflate.o libc/libm.o lib.o"
MODLD="ld -m elf_x86_64 -T mod.ld -nostdlib -z noexecstack --no-warn-rwx-segments --defsym=MODBASE=0x9000000"
mkdir -p store
$MODLD "$W"/obj/bos_main.o "$W"/obj/bos_surface.o "$W"/obj/bos_fetch.o "$W"/obj/bos_image.o "$W"/obj/bos_download.o "$W/nsres.o" "$W"/obj/netsurf/*.o "$W"/obj/lib*.o $LIBCO -o "$W/netsurf.elf"
objcopy -O binary "$W/netsurf.elf" store/NETSURF.BIN
# segundo enlace a 0x19000000 -> BIN reubicable (carga en RAM dinamica, como los ELF)
[ -x tools/mkreloc ] || gcc -O2 -Wall -o tools/mkreloc tools/mkreloc.c
${MODLD/0x9000000/0x19000000} "$W"/obj/bos_main.o "$W"/obj/bos_surface.o "$W"/obj/bos_fetch.o "$W"/obj/bos_image.o "$W"/obj/bos_download.o "$W/nsres.o" "$W"/obj/netsurf/*.o "$W"/obj/lib*.o $LIBCO -o "$W/netsurf.hi.elf"
objcopy -O binary "$W/netsurf.hi.elf" "$W/netsurf.hi"
tools/mkreloc store/NETSURF.BIN "$W/netsurf.hi" store/NETSURF.BIN.new && mv store/NETSURF.BIN.new store/NETSURF.BIN

rm -rf store/NETSURF                                # ya no hace falta: los recursos van dentro del .BIN

prueba() {   # programas de prueba de las bibliotecas
    cp "$2" "$W/$1.c"
    printf '\n#include <bos.h>\n#include "mod_head.h"\nBOS_MAIN(main)\n' >> "$W/$1.c"
    gcc $CFNOSSE -c "$W/$1.c" -o "$W/$1.o"
    $MODLD "$W/$1.o" tools/netsurf/NSLIBS.o libc/libc.o libc/inflate.o lib.o -o "$W/$1.elf"
    objcopy -O binary "$W/$1.elf" store/$(echo $1 | tr a-z A-Z).BIN
}
sed 's#"files/test.html"#"HD0.1:/TEST.HTM"#' "$NS/libdom/examples/dom-structure-dump.c" > "$W/dump_src.c"
prueba nsdump "$W/dump_src.c"
prueba nscss "$NS/libcss/examples/example1.c"
cp "$NS/libdom/examples/files/test.html" store/TEST.HTM
T=$(stat -c %s store/NETSURF.BIN)
echo "   NETSURF.BIN: $T bytes"
[ "$T" -le 2097152 ] || echo "   pasa de 2 MB: a la tienda va comprimido como store/NETSURF.PKG (make pkgs)"
echo "== listo. Para meterlo en la imagen (con icono en el escritorio):"
echo "   tools/mkbfs mkdir super-basicos.img /APPS; tools/mkbfs meter super-basicos.img store/NETSURF.BIN /APPS/NETSURF.BIN"
echo "   o en consola:  RUNBIN \"HD0.1:/APPS/NETSURF.BIN\"      (F10 o Ctrl+Q para salir)"
