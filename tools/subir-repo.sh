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
subir() {                      # sin fuerza: si en GitHub hay algo que aqui no, avisa y no borra nada
    git push && return 0
    echo "NO SE SUBIO. El commit esta guardado en $(pwd)."
    echo "  Permission denied (publickey): gh auth login"
    echo "  rejected / non-fast-forward:   git pull --no-rebase -X ours --no-edit origin main"
    echo "Despues vuelve a correr este script: sube lo pendiente."
    exit 1
}
git add -A
if git diff --cached --quiet; then
    if git rev-parse '@{u}' >/dev/null 2>&1 && [ "$(git rev-list --count '@{u}..HEAD')" = 0 ]; then
        echo "nada nuevo que subir"; exit 0
    fi
    echo "no hay cambios, pero hay commits sin subir:"
    subir; echo "listo"; exit 0
fi
git diff --cached --name-status | head -40
echo "($(git diff --cached --name-only | wc -l) archivos cambiados; se ven los primeros 40)"
printf 'subir como "%s"? (s/n) ' "$MSG"
read -r R || R=n
case "$R" in s|S|si|SI) ;; *) git reset -q; echo "cancelado: no se hizo commit ni push"; exit 0;; esac
git commit -q -m "$MSG"
subir
echo "listo: $MSG"
