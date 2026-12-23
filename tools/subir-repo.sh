#!/bin/sh
# subir-repo.sh - copia el codigo de pc-basic/ al clon del repo de GitHub y lo sube (git add, commit y push).
# Uso (desde pc-basic/):   tools/subir-repo.sh [carpeta del clon] ["mensaje del commit"]
#   por omision:           tools/subir-repo.sh ../repo "BASIC-OS <version>"
# Copia solo lo que .gitignore no ignora: nada de imagenes, .o, ISO, HUB.CFG, build-*/ ni las descargas grandes
# (FFmpeg, mruby, MicroPython). No borra nada que ya este en el repo. Necesita rsync y git.
set -e
cd "$(dirname "$0")/.."
V=$(sed -n 's/.*PCB_VERSION *"\([^"]*\)".*/\1/p' version.h | head -1)
REPO=${1:-../repo}
MSG=${2:-"BASIC-OS $V"}
command -v rsync >/dev/null || { echo "falta rsync (Arch: sudo pacman -S rsync)"; exit 1; }
[ -d "$REPO/.git" ] || { echo "$REPO no es un clon de git (git clone https://github.com/USUARIO/REPO $REPO)"; exit 1; }
if [ -d "$REPO/pc-basic" ]; then DEST="$REPO/pc-basic"          # el repo tiene la carpeta pc-basic/
elif [ -f "$REPO/Makefile" ]; then DEST="$REPO"                  # el codigo esta en la raiz del repo
else DEST="$REPO/pc-basic"; echo "(repo vacio: el codigo va a $DEST)"; fi
echo "copiando a $DEST ..."
rsync -a --filter=':- .gitignore' --exclude=.git ./ "$DEST/"
cd "$REPO"
git add -A
if git diff --cached --quiet; then echo "nada nuevo que subir"; exit 0; fi
git status --short | head -20
echo "($(git diff --cached --name-only | wc -l) archivos cambiados)"
git commit -q -m "$MSG"
git push
echo "listo: $MSG"
