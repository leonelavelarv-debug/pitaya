#!/usr/bin/env bash
# Prueba el compilador en la PC, sin ningún juego. Necesita g++, clang, lld y llvm.
#   bash pruebas/probar.sh [programas]
#   WC=/ruta/WiiCompiled bash pruebas/probar.sh     también el paso hacia su runtime (rt/wiicompiled.cpp)
set -euo pipefail
cd "$(dirname "$0")/.."; N="${1:-400}"
T="$(mktemp -d)"; trap 'rm -rf "$T"' EXIT
mal() { echo "FALLA: $*"; exit 1; }
g++ -std=c++17 pruebas/codificar.cpp -o "$T/cod"; "$T/cod" > "$T/cod.txt"; cut -f2 "$T/cod.txt" > "$T/cod.s"
llvm-mc --triple=aarch64 -filetype=obj "$T/cod.s" -o "$T/cod.o"; llvm-objcopy -O binary -j .text "$T/cod.o" "$T/cod.bin"
python3 - "$T" <<'P' || mal "codificación"
import struct, sys
b = open(sys.argv[1] + '/cod.bin', 'rb').read(); mal = 0
for k, l in enumerate(open(sys.argv[1] + '/cod.txt')):
    if struct.unpack_from('<I', b, 4 * k)[0] != int(l[:8], 16): print('distinta:', l.strip()); mal = 1
print('codificación: %d instrucciones iguales a las de LLVM' % (k + 1)); sys.exit(mal)
P
for f in rt/puente rt/cola pruebas/ganchos pruebas/cola_datos; do clang --target=aarch64-linux-gnu -c "$f.S" -o "$T/$(basename $f).o"; done
g++ -std=c++17 -O2 -ffp-contract=off -pthread -w pruebas/azar.cpp src/ppc.cpp src/imagen.cpp src/traducir.cpp src/orden.cpp src/elf.cpp rt/interprete.cpp -o "$T/azar"
S="${SEMILLA:-$RANDOM}"; echo "semilla $S"
for m in "0 guardar" "0x1000000000 guardar" "0 todo" "0x1000000000 todo" "0 sin" "0 guardar motor" "0x1000000000 guardar motor"; do echo "base y modo: $m"; "$T/azar" "$T" "$S" "$N" $m || mal "programas al azar"; S=$((S + N)); done
echo "programa en C, frente a esta PC:"; bash pruebas/nativa.sh || mal "programa en C"
if [ -n "${WC:-}" ]; then
  bash pruebas/wc.sh "$WC" "$T" || mal "rt/wiicompiled.cpp no compila"
  "$T/cuentas" || mal "cuentas distintas a las del runtime"
  g++ -std=c++17 -O2 -pthread -w pruebas/directas.cpp src/ppc.cpp src/imagen.cpp src/traducir.cpp src/orden.cpp src/elf.cpp rt/interprete.cpp -o "$T/directas"
  "$T/directas" "$T" || mal "interrupciones distintas a las del runtime"
  for m in "0x1000000000 guardar wc" "0x1000000000 todo wc"; do echo "base y modo: $m"; "$T/azar" "$T" "$S" "$N" $m || mal "programas al azar"; S=$((S + N)); done
fi
echo "TODO BIEN"
