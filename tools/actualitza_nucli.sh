#!/bin/sh
# actualitza_nucli.sh - Torna a copiar de M32Emu el nucli que fa servir el mesclador (models de dinàmica, circuits,
# processador de la WING, EQ de la M32, efectes, JSON). La llista és tools/nucli.txt.
#
#   tools/actualitza_nucli.sh [carpeta de M32Emu]      (per defecte: ../M32Emu)
#
# Després: compila, passa les proves (mixer_tests i --plugin-selftest) i, si tot va bé, fes-ne un commit.
# Si a M32Emu hi ha fitxers nous que el nucli necessita, la compilació ho dirà: afegeix-los a tools/nucli.txt.
set -e
cd "$(dirname "$0")/.."
SRC="${1:-../M32Emu}"
if [ ! -f "$SRC/core/WingEngine.h" ]; then echo "No trobo M32Emu a $SRC"; exit 1; fi
n=0
while read -r f; do
    [ -z "$f" ] && continue
    if [ -f "$SRC/$f" ]; then mkdir -p "$(dirname "$f")"; cp "$SRC/$f" "$f"; n=$((n + 1)); else echo "Falta a M32Emu: $f"; fi
done < tools/nucli.txt
echo "Copiats $n fitxers de $SRC (commit de M32Emu: $(git -C "$SRC" rev-parse --short HEAD 2>/dev/null || echo '?'))"
git status --short core | head -30
