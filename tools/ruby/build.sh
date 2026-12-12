#!/bin/sh
# build.sh - el paquete RUBY de la tienda: store/MRUBY.BIN, store/IRB.BIN y el metapaquete store/RUBY.BIN.
# Uso: tools/ruby/build.sh   (o make ruby, desde pc-basic/)
# Necesita: musl-gcc (Arch: pacman -S musl), ruby y rake (Arch: pacman -S ruby ruby-rake), git.
# La primera vez baja mruby 3.3.0 a tools/ruby/mruby y lo compila (un par de minutos).
set -e
cd "$(dirname "$0")"
TOP=$(cd ../.. && pwd)
MP=$TOP/tools/mplay
command -v musl-gcc >/dev/null || { echo "falta musl-gcc (Arch: sudo pacman -S musl)"; exit 1; }
command -v rake >/dev/null     || { echo "falta rake (Arch: sudo pacman -S ruby ruby-rake)"; exit 1; }
[ -d mruby ] || git clone --depth 1 -b 3.3.0 https://github.com/mruby/mruby.git mruby
( cd mruby && MRUBY_CONFIG=../bos_config.rb rake -j"$(nproc)" >/dev/null )
LIB=$PWD/build/bos/lib/libmruby.a
[ -f "$LIB" ] || { echo "no salio libmruby.a"; exit 1; }

MUSL=$(dirname "$(musl-gcc -v 2>&1 | grep -o '[^ "]*musl-gcc.specs' | head -1)")
[ -f "$MUSL/libc.a" ] || MUSL=/usr/lib/musl/lib                     # Arch
[ -f "$MUSL/libc.a" ] || MUSL=/usr/lib/x86_64-linux-musl            # Debian/Ubuntu
[ -f "$MUSL/libc.a" ] || { echo "no encuentro la libc.a de musl"; exit 1; }
LIBGCC=$(gcc -print-libgcc-file-name)
[ -x "$TOP/tools/mkreloc" ] || cc -O2 -Wall -o "$TOP/tools/mkreloc" "$TOP/tools/mkreloc.c"
CF="-DMRB_UTF8_STRING -DMRB_USE_DEBUG_HOOK -O2 -fno-pic -fno-pie -fno-stack-protector -fcf-protection=none -fno-asynchronous-unwind-tables -I$TOP -Imruby/include"
musl-gcc $CF -mgeneral-regs-only -c "$MP/linux.c" -o linux.o
musl-gcc -c "$MP/syscall.S" -o syscall.o
mkdir -p "$TOP/store"
for P in MRUBY IRB; do
    D=""; [ $P = IRB ] && D=-DIRB_MODE
    musl-gcc $CF $D -c main.c -o main_$P.o
    for B in 0x9000000 0x19000000; do               # dos enlaces: tools/mkreloc lo vuelve reubicable (bancos propios)
        O=$P.elf; [ $B = 0x19000000 ] && O=$P.hi.elf
        ld -m elf_x86_64 -T ruby.ld --defsym=MODBASE=$B -nostdlib -z noexecstack --no-warn-rwx-segments -o $O \
           main_$P.o linux.o syscall.o "$LIB" "$MUSL/libc.a" "$LIBGCC"
    done
    if [ "$(readelf -S $P.elf | awk '/\.tdata|\.tbss/ {print $6}' | grep -v '^0*$' | head -1)" != "" ]; then
        echo "AVISO: $P usa variables por hilo (TLS); la capa Linux no las prepara"; exit 1
    fi
    objcopy -O binary $P.elf $P.lo.bin
    objcopy -O binary $P.hi.elf $P.hi.bin
    "$TOP/tools/mkreloc" $P.lo.bin $P.hi.bin "$TOP/store/$P.BIN"
    rm -f $P.lo.bin $P.hi.bin $P.hi.elf
    echo "   store/$P.BIN: $(stat -c %s "$TOP/store/$P.BIN") bytes, reubicable (limite de PKG para subir: 2097152)"
done
# el metapaquete: un modulo de la tienda normal (sin musl), solo con su ficha
gcc -m64 -ffreestanding -fno-pic -fno-pie -fno-stack-protector -fno-builtin -fno-asynchronous-unwind-tables -fcf-protection=none \
    -mgeneral-regs-only -mno-red-zone -mcmodel=small -Os -I"$TOP" -c ruby_meta.c -o ruby_meta.o
ld -m elf_x86_64 -T "$TOP/mod.ld" -nostdlib -z noexecstack --no-warn-rwx-segments --defsym=MODBASE=0x9000000 ruby_meta.o -o RUBY.elf
ld -m elf_x86_64 -T "$TOP/mod.ld" -nostdlib -z noexecstack --no-warn-rwx-segments --defsym=MODBASE=0x19000000 ruby_meta.o -o RUBY.hi.elf
objcopy -O binary RUBY.elf RUBY.lo.bin
objcopy -O binary RUBY.hi.elf RUBY.hi.bin
"$TOP/tools/mkreloc" RUBY.lo.bin RUBY.hi.bin "$TOP/store/RUBY.BIN"
rm -f RUBY.lo.bin RUBY.hi.bin RUBY.hi.elf
echo "   store/RUBY.BIN: $(stat -c %s "$TOP/store/RUBY.BIN") bytes (metapaquete: Contains [mruby, irb])"
echo "Para probar sin el hub: make super (van a /APPS) y en BASIC:  RUNBIN \"HD0.1:/APPS/IRB.BIN\""
