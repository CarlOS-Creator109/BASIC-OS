#!/bin/sh
# hubsync.sh - pone en el hub los paquetes recien compilados de store/: borra la version vieja y sube la nueva.
#
# Uso (desde pc-basic/, con HUB_URL y HUB_KEY exportadas):
#   tools/hubsync.sh            reemplaza en el hub cada .BIN de store/ que cambio (o que el hub no tiene)
#   tools/hubsync.sh --todo     ademas BORRA del hub los .BIN que ya no estan en store/ (subidos por otros, viejos...)
#   tools/hubsync.sh --ver      solo dice lo que haria, sin tocar nada
#
# Los iguales (mismo SHA-256) no se tocan. Un .BIN de mas de 2 MB (MPLAY) no cabe en el hub tal cual: se sube su
# store/NOMBRE.PKG (comprimido, make pkgs) y se borra del hub el NOMBRE.BIN viejo. La descripcion sale de la ficha del .BIN (BIN_META, "Description:");
# si no tiene, se conserva la que ya tenia en el hub. Los metapaquetes (con "Contains:") se suben al final, cuando ya
# esta lo que contienen. La clave nunca va en la linea de comandos de curl: va en un archivo temporal 0600.
set -e
cd "$(dirname "$0")/.."
: "${HUB_URL:?exporta HUB_URL (https://basic-os.onrender.com)}"
: "${HUB_KEY:?exporta HUB_KEY}"
TODO=0; VER=0
for a in "$@"; do
    case "$a" in --todo) TODO=1 ;; --ver) VER=1 ;; *) echo "opcion desconocida: $a"; exit 1 ;; esac
done
MAX=2097152
PKGMAX=16777216
umask 077
TMP=$(mktemp -d)
trap 'rm -rf "$TMP"' EXIT

echo "Leyendo la lista de $HUB_URL (si Render esta dormido tarda un poco)..."
curl -sf -m 180 --retry 3 --retry-delay 5 "$HUB_URL/list" > "$TMP/list" || { echo "no pude leer $HUB_URL/list"; exit 1; }
grep -E '^[A-Z0-9_~-]+\.(BIN|BAS) ' "$TMP/list" > "$TMP/hub" || true
echo "El hub tiene $(wc -l < "$TMP/hub") paquetes."

hub_sha()  { awk -v n="$1" '$1 == n { print $3 }' "$TMP/hub"; }
hub_desc() { awk -v n="$1" '$1 == n { $1 = $2 = $3 = ""; sub(/^ +/, ""); print }' "$TMP/hub"; }
ficha()    { strings -n 8 "$1" | grep -m1 "^$2: " | sed "s/^$2: //" | cut -c1-120; }

post() {    # post RUTA CUERPO -> respuesta
    curl -s -m 180 --retry 2 --retry-delay 5 --data-binary @"$2" "$HUB_URL$1"
}
borrar() {
    printf 'BOSDEL 1\n%s\n%s\n' "$1" "$HUB_KEY" > "$TMP/del"
    printf '   borrar %-13s ' "$1"
    [ $VER = 1 ] && { echo "(--ver)"; return; }
    post /delete "$TMP/del"
}
subir() {   # subir ARCHIVO NOMBRE DESCRIPCION
    printf 'BOSUP 1\n%s\n%s\n%s\n' "$2" "$HUB_KEY" "$3" > "$TMP/up"
    cat "$1" >> "$TMP/up"
    printf '   subir  %-13s ' "$2"
    [ $VER = 1 ] && { echo "(--ver) $3"; return; }
    post /upload "$TMP/up"
}

# primero los programas, luego los comprimidos (.PKG) y al final los metapaquetes
: > "$TMP/orden"
for f in store/*.BIN store/*.PKG; do
    [ -f "$f" ] || continue
    case "$f" in *.PKG) echo "2 $f" ;;
    *) if strings -n 8 "$f" | grep -q '^Contains: '; then echo "3 $f"; else echo "1 $f"; fi ;; esac >> "$TMP/orden"
done
sort "$TMP/orden" | while read -r _ f; do
    n=$(basename "$f")
    sz=$(stat -c %s "$f")
    case "$n" in
    *.PKG)
        if [ "$sz" -gt $PKGMAX ]; then echo "   (salto $n: $sz bytes, pasa de 16 MB)"; continue; fi
        b=${n%.PKG}.BIN                     # el .PKG reemplaza al .BIN suelto que hubiera en el hub
        [ -n "$(hub_sha "$b")" ] && borrar "$b" ;;
    *)
        if [ "$sz" -gt $MAX ]; then
            if [ -f "store/${n%.BIN}.PKG" ]; then echo "   ($n: $sz bytes; va comprimido en ${n%.BIN}.PKG)"
            else echo "   (salto $n: $sz bytes, pasa de 2 MB; hazle su .PKG con: make pkgs)"; fi
            continue
        fi ;;
    esac
    sha=$(sha256sum "$f" | cut -c1-64)
    old=$(hub_sha "$n")
    if [ "$old" = "$sha" ]; then
        echo "   igual  $n"
        continue
    fi
    case "$n" in
    *.PKG) d=$(gzip -dc "$f" | strings -n 8 | grep -m1 '^Description: ' | sed 's/^Description: //' | cut -c1-110)
           [ -n "$d" ] && d="$d (comprimido)" ;;
    *)     d=$(ficha "$f" Description) ;;
    esac
    [ -n "$d" ] || d=$(hub_desc "$n")
    [ -n "$d" ] || d=$(hub_desc "${n%.*}.BIN")
    [ -n "$old" ] && borrar "$n"
    subir "$f" "$n" "$d"
done

# lo que el hub tiene y store/ ya no
extra=""
for n in $(awk '{print $1}' "$TMP/hub"); do
    case "$n" in
    *.BIN) [ -f "store/$n" ] || [ -f "store/${n%.BIN}.PKG" ] || extra="$extra $n" ;;
    *.PKG) [ -f "store/$n" ] || extra="$extra $n" ;;
    esac
done
if [ -n "$extra" ]; then
    if [ $TODO = 1 ]; then
        echo "Borrando del hub lo que ya no esta en store/:"
        for n in $extra; do borrar "$n"; done
    else
        echo "En el hub pero no en store/ (no se tocan; con --todo se borran):$extra"
    fi
fi
echo "Listo."
