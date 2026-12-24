#!/bin/sh
# mksdk.sh - arma el kit de desarrollo (BOS-SDK-VERSION.tar.gz) para quien quiera hacer programas sin el arbol entero.
# Uso (desde pc-basic/, con el sistema de 64 bits ya compilado):  make sdk
# Junta: kapi.h, mod_head.h, version.h, mod.ld, lib.o, libc/ (libc.o, libm.o, include/), sys/{wtk,ui,binicon,binmeta}.h,
# bos-gcc, mkbfs y mkreloc (estaticos, con fuentes), docs, y los ejemplos de tools/sdk + los de Ruby y Python.
set -e
cd "$(dirname "$0")/.."
V=$(sed -n 's/.*PCB_VERSION *"\([^"]*\)".*/\1/p' version.h | head -1)
D=build-sdk/BOS-SDK-$V
for f in lib.o libc/libc.o libc/libm.o; do [ -f "$f" ] || { echo "falta $f: compila primero (make && make libc)"; exit 1; }; done
[ "$(od -An -tx1 -j4 -N1 lib.o | tr -d ' ')" = 02 ] || { echo "lib.o es de 32 bits: compila el de 64 (make)"; exit 1; }
rm -rf build-sdk && mkdir -p "$D/sys" "$D/libc" "$D/tools/src" "$D/docs"
cp -r tools/sdk/. "$D/"
cp kapi.h mod_head.h version.h mod.ld lib.o "$D/"
cp -r libc/include "$D/libc/" && cp libc/libc.o libc/libm.o "$D/libc/"
cp sys/wtk.h sys/ui.h sys/binicon.h sys/binmeta.h "$D/sys/"
cp tools/bos-gcc "$D/tools/"
cp tools/mkbfs.c bfs.c bfs.h bosfs.c bosfs.h tools/mkreloc.c "$D/tools/src/"
gcc -O2 -static -w -I"$D/tools/src" -DBFS_HOST -o "$D/tools/mkbfs" "$D/tools/src/mkbfs.c" "$D/tools/src/bfs.c" "$D/tools/src/bosfs.c"
gcc -O2 -static -w -o "$D/tools/mkreloc" "$D/tools/src/mkreloc.c"
cp KAPI.md docs/RING3.md docs/RUBY-WTK.md docs/PYTHON.md "$D/docs/"
mkdir -p "$D/ejemplos/ruby" "$D/ejemplos/python"
cp tools/ruby/ejemplos/VENTANA.RB "$D/ejemplos/ruby/"
cp tools/python/ejemplos/*.PY "$D/ejemplos/python/"
( cd "$D" && make >/dev/null )                          # que los ejemplos compilen con el kit tal cual
( cd build-sdk && tar czf "BOS-SDK-$V.tar.gz" --mode='u+rw,go+r' "BOS-SDK-$V" )
echo "   build-sdk/BOS-SDK-$V.tar.gz ($(stat -c %s "build-sdk/BOS-SDK-$V.tar.gz") bytes)"
