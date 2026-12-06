#!/bin/sh
# Compila BUSYBOX.ELF para BASIC-OS. Uso: tools/busybox/build.sh   (desde pc-basic/)
#
# El cargador de anillo 3 (elf_ok/load_elf en user.c) solo acepta ELF64 x86-64 **static-pie**, asi
# que busybox va con musl y -static-pie. Sale en user/bin/BUSYBOX.ELF.
#
# Antes esto era un binario suelto dentro de user/bin/ sin fuente ni receta: si se borraba, se perdia.
set -e
cd "$(dirname "$0")/../.."
AQUI=$(pwd)
DIR=tools/busybox/src
MUSL=$(command -v musl-gcc || echo /usr/lib/musl/bin/musl-gcc)

[ -d "$DIR" ] || git clone --depth 1 https://github.com/mirror/busybox.git "$DIR"

# busybox necesita cabeceras del kernel (linux/, asm/, mtd/...) que musl no trae. Se le exponen
# esas carpetas y solo esas: meter /usr/include entero mezclaria las cabeceras de glibc y rompe.
INC=$(mktemp -d)
for d in linux asm asm-generic mtd sound rdma; do
    [ -d "/usr/include/$d" ] && ln -sfn "/usr/include/$d" "$INC/$d"
done
[ -d /usr/include/x86_64-linux-gnu/asm ] && ln -sfn /usr/include/x86_64-linux-gnu/asm "$INC/asm"

cd "$DIR"
[ -f .config ] || {
    make defconfig
    sed -i 's/^# CONFIG_STATIC is not set/CONFIG_STATIC=y/; s/^# CONFIG_PIE is not set/CONFIG_PIE=y/' .config
    grep -q '^CONFIG_STATIC=y' .config || echo 'CONFIG_STATIC=y' >> .config
    grep -q '^CONFIG_PIE=y'    .config || echo 'CONFIG_PIE=y'    >> .config
}
make -j"$(nproc 2>/dev/null || echo 2)" CC="$MUSL" HOSTCC=gcc \
     CONFIG_EXTRA_CFLAGS="-static-pie -fPIE -I$INC"

cd "$AQUI"
cp "$DIR/busybox" user/bin/BUSYBOX.ELF
rm -rf "$INC"
echo
echo "user/bin/BUSYBOX.ELF listo:"
file -b user/bin/BUSYBOX.ELF
case "$(file -b user/bin/BUSYBOX.ELF)" in
  *static-pie*) echo "  (static-pie: lo carga BASIC-OS)" ;;
  *) echo "  OJO: no salio static-pie; BASIC-OS lo rechazaria con ?BAD MODULE ERROR"; exit 1 ;;
esac
