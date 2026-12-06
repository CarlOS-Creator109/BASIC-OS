#!/bin/sh
# donde.sh 0xRIP   -> en que funcion del kernel cayo y que instruccion es
# Uso:  ./donde.sh 0x1B82E        (desde la carpeta pc-basic, con kernel.elf recien compilado)
A=${1:-0x1B82E}
N=$(printf %d "$A" 2>/dev/null) || { echo "dame la direccion en hex, p.ej. ./donde.sh 0x1B82E"; exit 1; }
[ -f kernel.elf ] || { echo "no encuentro kernel.elf; corre esto desde pc-basic/ despues de make"; exit 1; }

echo "=== funcion que contiene $A ==="
nm -n kernel.elf | grep ' [tTwW] ' | while read ad tipo nombre; do
    v=$(printf %d "0x$ad")
    if [ "$v" -le "$N" ]; then ultimo="$v $nombre";
    else [ -n "$ultimo" ] && set -- $ultimo && echo "  $2   (empieza en 0x$(printf %X $1), +$((N-$1)) bytes)"; break; fi
    echo "$ultimo" > /tmp/.donde_ult
done
[ -s /tmp/.donde_ult ] && set -- $(cat /tmp/.donde_ult) && echo "  (ultimo simbolo antes: $2)"

echo
echo "=== instrucciones alrededor ==="
objdump -d --start-address=$((N-40)) --stop-address=$((N+24)) kernel.elf | sed -n '/^ /p'
echo
echo "=== la del fallo es la que empieza en $(printf %x $N) ==="
