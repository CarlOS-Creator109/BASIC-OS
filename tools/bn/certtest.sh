#!/bin/bash
# certtest.sh - prueba que BN acepte los certificados buenos y rechace los malos. GPL-2.0-or-later.
# Arma una autoridad de prueba con openssl, levanta un servidor TLS 1.3 local con cada certificado y conecta con
# tools/bn/tlstest (el mismo tls.c y x509.c del sistema). Uso: make bn-cert-test   (puerto: PUERTO=8443)
BIN=$(cd "$(dirname "$0")" && pwd)/tlstest; PUERTO=${PUERTO:-8443}
D=$(mktemp -d) || exit 1; trap 'rm -rf "$D"' EXIT; cd "$D" || exit 1
cat > c.cnf <<'C'
[ca]
basicConstraints=critical,CA:TRUE
keyUsage=critical,keyCertSign
[hoja]
basicConstraints=CA:FALSE
subjectAltName=DNS:localhost
[otra]
basicConstraints=CA:FALSE
subjectAltName=DNS:mipagina.test
C
clave() { openssl ecparam -name prime256v1 -genkey -noout -out "$1.key"; }
hacer() {   # nombre, tipo, quien firma, desde, hasta
    clave "$1"; openssl req -new -key "$1.key" -subj "/CN=$1" -out "$1.csr" -config <(printf '[req]\ndistinguished_name=d\n[d]\n') 2>/dev/null
    : > "idx_$1"
    printf '[ca]\ndefault_ca=d\n[d]\ndatabase=idx_%s\nserial=ser\nnew_certs_dir=.\ndefault_md=sha256\npolicy=p\n[p]\ncommonName=supplied\n' "$1" > "$1.cnf"
    openssl ca -batch -config "$1.cnf" -cert "$3.pem" -keyfile "$3.key" -in "$1.csr" -out "$1.pem" -notext \
        -startdate "$4" -enddate "$5" -extfile c.cnf -extensions "$2" > /dev/null 2> err || { cat err; exit 1; }
}
echo 1000 > ser; clave raiz
printf '[req]\ndistinguished_name=d\nx509_extensions=v\n[d]\n[v]\nbasicConstraints=critical,CA:TRUE\n' > r.cnf
openssl req -x509 -new -key raiz.key -subj /CN=raiz -days 9000 -out raiz.pem -config r.cnf
openssl x509 -in raiz.pem -outform der -out raiz.der
A=20260101000000Z; Z=20300101000000Z
hacer inter ca raiz $A $Z;            hacer interv ca raiz $A 20261201000000Z
hacer buena hoja inter $A $Z;         hacer vencida hoja inter $A 20261220000000Z
hacer futura hoja inter 20270601000000Z $Z;   hacer larga hoja inter $A 20600101000000Z
clave propia; openssl req -x509 -new -key propia.key -subj /CN=propia -days 900 -out propia.pem -config <(printf '[req]\ndistinguished_name=d\nx509_extensions=v\n[d]\n[v]\nbasicConstraints=CA:FALSE\nsubjectAltName=DNS:localhost\n')
huella() { openssl x509 -in "$1.pem" -outform der | sha256sum | cut -d' ' -f1; }
hacer deviejo hoja interv $A $Z;      hacer web otra inter $A $Z;      hacer falsa hoja web $A $Z
AHORA=1798056000; mal=0            # 23 dic 2026, 20:00 UTC
probar() {  # que se espera, descripcion, hoja, resto de la cadena, hora, aceptados
    cat $4 > resto.pem
    openssl s_server -accept "$PUERTO" -cert "$3.pem" $([ -s resto.pem ] && echo "-cert_chain resto.pem") -key "$3.key" -tls1_3 -www > /dev/null 2>&1 & p=$!
    sleep 0.5; r=$(timeout 10 "$BIN" localhost "$PUERTO" / raiz.der "$5" $6 2>&1 > /dev/null); kill $p; wait $p 2>/dev/null
    case "$r" in *ACEPTADO*) s=aceptado;; *VERIFICADO*) s=verificado;; *"handshake TLS 1.3 OK"*) s=sin-confirmar;; *"no es de fiar"*) s=rechazado;; *) s=error;; esac
    if [ $s = "$1" ]; then echo "  bien  $2: $s"; else echo "  MAL   $2: $s (se esperaba $1)"; mal=1; fi
}
probar verificado    "certificado bueno"                 buena   inter.pem $AHORA
probar verificado    "valido hasta 2060"                 larga   inter.pem $AHORA
probar rechazado     "vencido"                           vencida inter.pem $AHORA
probar rechazado     "todavia no vale"                   futura  inter.pem $AHORA
probar rechazado     "intermedio vencido"                deviejo interv.pem $AHORA
probar rechazado     "firmado por un certificado normal" falsa   "web.pem inter.pem" $AHORA
probar sin-confirmar "bueno, pero con el reloj en 2001"  buena   inter.pem 1000000000
probar rechazado     "hecho en casa"                     propia  /dev/null $AHORA
echo "otro.host $(huella propia)" > ex; echo "LOCALHOST $(huella propia)" >> ex
probar aceptado      "hecho en casa, aceptado con confiar" propia /dev/null $AHORA ex
echo "localhost $(huella buena)" > ex
probar rechazado     "hecho en casa, aceptado era otro"  propia  /dev/null $AHORA ex
echo -n "localhost $(huella propia | cut -c1-40)" > ex
probar rechazado     "lista de aceptados cortada"        propia  /dev/null $AHORA ex
[ $mal = 0 ] && echo "certificados: todo bien"
exit $mal
