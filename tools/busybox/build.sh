#!/bin/sh
# build.sh - BusyBox para el ring 3 de BASIC-OS: musl estatico y PIE -> user/bin/BUSYBOX.ELF
# Necesita musl-gcc (Arch: pacman -S musl; Debian/Ubuntu: apt install musl-tools) y git.
#   tools/busybox/build.sh
# Se usa: RUN3 "HD0.1:/BIN/BUSYBOX.ELF","sh"   (o desde SH.ELF: ls, grep, sed... caen en busybox)
set -e
D=$(cd "$(dirname "$0")" && pwd)
ROOT=$(cd "$D/../.." && pwd)
W=$D/work
[ -d "$W/busybox" ] || git clone --depth 1 https://github.com/mirror/busybox.git "$W/busybox"
cd "$W/busybox"
git checkout -- libbb/appletlib.c
patch -p1 < "$D/bos.patch"                   # applets sin distinguir mayusculas; argv[0] "HD0.1:/BIN/X.ELF" -> "x"
cp "$D/busybox.config" .config
yes "" | make oldconfig > /dev/null
make -j"$(nproc)" CC="$D/bbcc" HOSTCC=gcc
cp busybox "$ROOT/user/bin/BUSYBOX.ELF"
ls -l "$ROOT/user/bin/BUSYBOX.ELF"
