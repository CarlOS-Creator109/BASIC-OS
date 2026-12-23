#!/bin/sh
# build.sh - PYTHON.ELF: MicroPython (port unix) como programa de anillo 3 de BASIC-OS.
# Uso: tools/python/build.sh   (o make python, desde pc-basic/)
# Necesita: musl-gcc, git, python3 y make. La primera vez baja MicroPython 1.24.1 a tools/python/micropython.
# Sale user/bin/PYTHON.ELF (static-pie con musl, solo reubicaciones RELATIVE: lo carga user.c como a BusyBox).
# Sin ffi, hilos, btree ni ssl (para HTTPS en BOS estan BN y COSMOS); con socket, json, re, os, time, math...
set -e
cd "$(dirname "$0")"
TOP=$(cd ../.. && pwd)
command -v musl-gcc >/dev/null || { echo "falta musl-gcc (Arch: sudo pacman -S musl)"; exit 1; }
if [ ! -d micropython ]; then
    git clone --depth 1 -b v1.24.1 https://github.com/micropython/micropython.git micropython
    ( cd micropython && git submodule update --init --depth 1 lib/micropython-lib )
fi
make -C micropython/mpy-cross -j"$(nproc)" >/dev/null
make -C micropython/ports/unix -j"$(nproc)" CC=musl-gcc \
     MICROPY_PY_FFI=0 MICROPY_PY_THREAD=0 MICROPY_PY_BTREE=0 MICROPY_PY_SSL=0 MICROPY_SSL_AXTLS=0 \
     MICROPY_SSL_MBEDTLS=0 MICROPY_PY_BLUETOOTH=0 \
     LDFLAGS_EXTRA="-static-pie" CFLAGS_EXTRA="-fPIE -Wno-error" >/dev/null
cp micropython/ports/unix/build-standard/micropython "$TOP/user/bin/PYTHON.ELF"
echo "   user/bin/PYTHON.ELF: $(stat -c %s "$TOP/user/bin/PYTHON.ELF") bytes (MicroPython 1.24.1)"
