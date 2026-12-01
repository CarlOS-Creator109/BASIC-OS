#!/bin/bash
# tools/netsurf/build.sh - bibliotecas de NetSurf compiladas con la libc de BASIC-OS (paso 1 del port de NetSurf).
#
# Baja netsurf-all-3.11, compila sus bibliotecas en Linux (eso genera los .c que salen de perl/gperf) y luego vuelve a
# compilar esas mismas fuentes con -nostdinc + libc/include de BASIC-OS. Resultado:
#   tools/netsurf/NSLIBS.o   wapcaplet + parserutils + hubbub + libcss + libdom (HTML) + nsutils + nsgif + nsbmp
#   store/NSDUMP.BIN         prueba: arbol DOM de HD0.1:/TEST.HTM   (RUNBIN "HD0.1:/NSDUMP.BIN")
#   store/NSCSS.BIN          prueba: estilos calculados por libcss  (RUNBIN "HD0.1:/NSCSS.BIN")
# Necesita: gcc, make, perl, gperf, curl  (Arch: sudo pacman -S --needed gperf perl curl)
set -e
cd "$(dirname "$0")/../.."
PB=$(pwd)
W=$PB/tools/netsurf/work
VER=3.11
mkdir -p "$W"
for t in gperf perl curl make gcc; do command -v $t >/dev/null || { echo "falta $t (Arch: sudo pacman -S --needed $t)"; exit 1; }; done
make libc   # siempre: si la libc cambio hay que recompilarla

if [ ! -d "$W/netsurf-all-$VER" ]; then
    echo "== bajando netsurf-all-$VER"
    curl -fL -o "$W/ns.tar.gz" https://download.netsurf-browser.org/netsurf/releases/source-full/netsurf-all-$VER.tar.gz
    tar xzf "$W/ns.tar.gz" -C "$W"
    rm "$W/ns.tar.gz"
fi
NS=$W/netsurf-all-$VER
H=$W/host
LIBS="libwapcaplet libparserutils libhubbub libcss libdom libnsutils libnsgif libnsbmp"

echo "== compilando en Linux (genera fuentes)"
make -C "$NS/buildsystem" install PREFIX="$H" >/dev/null
export PKG_CONFIG_PATH=$H/lib/pkgconfig
for l in $LIBS; do
    make -C "$NS/$l" install PREFIX="$H" NSSHARED="$H/share/netsurf-buildsystem" WARNFLAGS=-w > "$W/host_$l.log" 2>&1 || { echo "fallo $l en Linux:"; grep -m5 -E "error|Error" "$W/host_$l.log"; exit 1; }
done

CF="-std=gnu17 -m64 -ffreestanding -fno-pic -fno-pie -fno-stack-protector -fno-builtin -fno-asynchronous-unwind-tables
    -fcf-protection=none -mgeneral-regs-only -mno-red-zone -mcmodel=small -Os -w -nostdinc -isystem $(gcc -print-file-name=include)
    -I $PB/libc/include -I $PB -I $H/include -include $PB/tools/netsurf/nsdefs.h -D__BASIC_OS__"

echo "== compilando para BASIC-OS"
rm -rf "$W/obj"; mkdir -p "$W/obj"
for l in $LIBS; do
    cd "$NS/$l"
    B=$(ls -d build-*release-lib-static | head -1)
    ok=0; bad=0
    for f in $(find src bindings -name '*.c' 2>/dev/null | grep -v test | grep -v css_property_parser_gen | grep -v bindings/xml); do
        if gcc $CF -I include -I src -I . -I $B -I $B/src -c $f -o "$W/obj/${l}_$(echo $f | tr / _).o" 2>>"$W/bos_$l.log"; then ok=$((ok+1)); else bad=$((bad+1)); echo "FALLA $l/$f"; fi
    done
    echo "   $l: $ok archivos"
    cd "$PB"
done
ld -r -o tools/netsurf/NSLIBS.o "$W"/obj/*.o
nm -u tools/netsurf/NSLIBS.o | awk '{print $2}' | sort -u > "$W/need.txt"
(nm --defined-only libc/libc.o; nm --defined-only libc/inflate.o; nm --defined-only lib.o) | awk '{print $3}' | sort -u > "$W/have.txt"
falta=$(comm -23 "$W/need.txt" "$W/have.txt")
[ -z "$falta" ] || { echo "la libc no tiene: $falta"; exit 1; }
echo "   NSLIBS.o listo, la libc cubre todo"

MODLD="ld -m elf_x86_64 -T mod.ld -nostdlib -z noexecstack --no-warn-rwx-segments --defsym=MODBASE=0x9000000"
mkdir -p store
prueba() {   # prueba NOMBRE fuente.c
    cp "$2" "$W/$1.c"
    printf '\n#include <bos.h>\n#include "mod_head.h"\nBOS_MAIN(main)\n' >> "$W/$1.c"
    gcc $CF -c "$W/$1.c" -o "$W/$1.o"
    $MODLD "$W/$1.o" tools/netsurf/NSLIBS.o libc/libc.o libc/inflate.o lib.o -o "$W/$1.elf"
    objcopy -O binary "$W/$1.elf" store/$(echo $1 | tr a-z A-Z).BIN
}
sed 's#"files/test.html"#"HD0.1:/TEST.HTM"#' "$NS/libdom/examples/dom-structure-dump.c" > "$W/dump_src.c"
prueba nsdump "$W/dump_src.c"
prueba nscss "$NS/libcss/examples/example1.c"
cp "$NS/libdom/examples/files/test.html" store/TEST.HTM
echo "== listo: store/NSDUMP.BIN, store/NSCSS.BIN y store/TEST.HTM (copialos a la particion y usa RUNBIN)"
