#!/bin/sh
# mkpkg.sh - arma un paquete comprimido de la tienda: store/NOMBRE.PKG = tar.gz con archivos sueltos (sin carpetas).
#
#   tools/mkpkg.sh MPLAY store/MPLAY.BIN [store/MPLAYAV1.BIN ...]
#   tools/mkpkg.sh --grandes      un .PKG por cada store/*.BIN de mas de 2 MB (los que no caben en el hub tal cual)
#
# PKG (dentro de BOS) baja el .PKG a /.CACHEPKG, lo desempaqueta en /APPS y abre NOMBRE.BIN si viene dentro.
# Los nombres van en MAYUSCULAS y sin ruta, como los quiere BOS. gzip -9 -n: el mismo .PKG da el mismo SHA-256.
set -e
cd "$(dirname "$0")/.."
hacer() {
    n=$1; shift
    t=$(mktemp -d)
    for f in "$@"; do cp "$f" "$t/$(basename "$f" | tr a-z A-Z)"; done
    ( cd "$t" && tar --owner=0 --group=0 --numeric-owner --mtime=@0 --format=ustar -cf - $(ls | sort) ) | gzip -9 -n > "store/$n.PKG"
    rm -rf "$t"
    echo "   store/$n.PKG: $(stat -c %s "store/$n.PKG") bytes ($*)"
}
if [ "$1" = "--grandes" ]; then
    for f in store/*.BIN; do
        [ "$(stat -c %s "$f")" -gt 2097152 ] || continue
        n=$(basename "$f" .BIN)
        extra=""
        [ "$n" = MPLAY ] && [ -f store/MPLAYAV1.BIN ] && extra=store/MPLAYAV1.BIN   # el plugin AV1 va con MPLAY
        hacer "$n" "$f" $extra
    done
    exit 0
fi
[ $# -ge 2 ] || { echo "uso: tools/mkpkg.sh NOMBRE archivo... | --grandes"; exit 1; }
n=$(echo "$1" | tr a-z A-Z); shift
hacer "$n" "$@"
