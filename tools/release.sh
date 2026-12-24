#!/bin/sh
# release.sh - deja en release/ lo que se sube a un release de GitHub, con el nombre de la version (version.h).
# Uso (desde pc-basic/, despues de: make clean && make && make super && make boskernel && make live && make sdk):
#   tools/release.sh
# Salen: super-basicos (el BOS completo, 64 y 32 bits), bos-kernel (el kernel solo, init en ring 3) y los disquetes
# pc-basic (64 bits) y pc-basic32 (32 bits, para v86). Las imagenes grandes van en .xz (la de 1 GB queda en unos MB).
set -e
cd "$(dirname "$0")/.."
V=$(sed -n 's/^.define PCB_VERSION *"\(.*\)".*/\1/p' version.h)
E=$(sed -n 's/^.define PCB_ETAPA *"\(..*\)".*/\1/p' version.h | tr 'A-Z ' 'a-z-' | sed 's/pre-release-/pre/')
TAG=$V${E:+-$E}
for f in super-basicos.img bos-kernel.img pc-basic.img pc-basic32.img; do
    [ -f "$f" ] || { echo "falta $f: corre antes make && make super && make boskernel"; exit 1; }
done
rm -rf release && mkdir release
echo "Comprimiendo (xz, todos los nucleos)..."
xz -T0 -6 -k -c super-basicos.img > "release/basic-os-$TAG-super.img.xz"
xz -T0 -6 -k -c bos-kernel.img    > "release/basic-os-$TAG-bos-kernel.img.xz"
if [ -f basicos-live.iso ]; then          # la ISO live (make live): en .xz (160 MB -> unos MB); xz -d antes de grabarla o de usarla con Ventoy
    xz -T0 -6 -k -c basicos-live.iso > "release/basic-os-$TAG-live.iso.xz"
else
    echo "(sin basicos-live.iso: make live si quieres subir la ISO)"
fi
if [ -f "build-sdk/BOS-SDK-$V.tar.gz" ]; then       # el kit de desarrollo (make sdk)
    cp "build-sdk/BOS-SDK-$V.tar.gz" release/
else
    echo "(sin build-sdk/BOS-SDK-$V.tar.gz: make sdk si quieres subir el kit de desarrollo)"
fi
cp pc-basic.img   "release/basic-os-$TAG-disquete-64.img"
cp pc-basic32.img "release/basic-os-$TAG-disquete-32.img"
( cd release && sha256sum * > SHA256SUMS )
ls -l release
echo
echo "Etiqueta: $TAG"
FLAG=--latest; [ -n "$E" ] && FLAG=--prerelease     # la final sale como la ultima version, no como pre-release
GT=Main-$V; [ -n "$E" ] && GT=Pre-$TAG             # las etiquetas del repo: Main-0008 la final, Pre-0008-... las de prueba
echo "Con el codigo ya en main, desde el clon del repo:"
echo "  git tag $GT && git push origin $GT"
echo "  gh release create $GT $FLAG --title \"Basic OS Release $TAG\" --notes-file docs/RELEASE-$TAG.md $(pwd)/release/*"
