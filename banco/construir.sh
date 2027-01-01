#!/usr/bin/env bash
# Hace banco/salida/banco-64 y banco-0: el mismo trabajo, traducido como ahora y por Pitaya.
#   BIZNAGA=/ruta/biznaga-skyward WC=/ruta/WiiCompiled bash banco/construir.sh [clases]
# banco-64 usa la memoria donde la pone WiiCompiled; banco-0, en la misma dirección que la Wii.
set -euo pipefail
R="$(cd "$(dirname "$0")/.." && pwd)"; N="${1:-48}"
T="$(mktemp -d)"; trap 'rm -rf "$T"' EXIT
source "$R/pruebas/piezas.sh"
mkdir -p "$R/banco/salida"
sed 's|CpuContextScope sc(&C);|if(GANCHO)GANCHO(); &|; s|^extern "C" void principal|extern "C" { void (*GANCHO)(); extern const int N_CLASES; const int N_CLASES=CLASES; }\n&|' "$B/base.cpp" > "$T/base2.cpp"
grep -q 'if(GANCHO)GANCHO()' "$T/base2.cpp" || { echo "ERROR: cambió base.cpp de biznaga-skyward" >&2; exit 1; }
clang++ $ARM -std=c++17 -O2 -ffp-contract=off -w -DTARGET_PC -DMKW_TRANSLATED_GUEST_REGION=0 -I"$WC/runtime/include" -I"$B" -c "$T/base2.cpp" -o "$T/base2.o"
printf '.section .rodata\n.globl DATOS, DATOS_FIN\nDATOS: .incbin "%s"\nDATOS_FIN:\n.globl manejar_pitaya\n.set manejar_pitaya, pit_f_80006000\n' "$T/datos.bin" > "$T/d.S"
sed -i 's/^.set.*//; s/^.globl manejar_pitaya//' "$T/d.S"
clang --target=aarch64-linux-gnu -c "$T/d.S" -o "$T/d.o"
for m in "64 0x1000000000" "0 0"; do
  set -- $m
  "$T/pitaya" "$T/ppc.elf" -o "$T/pit.o" --simbolos "$T/simbolos.txt" --base "$2" > "$T/pit.log"
  clang --target=aarch64-linux-gnu -mcpu=cortex-a53 -O2 -ffreestanding -fno-stack-protector -fno-builtin -w -DBANCO_BASE="$2ul" -c "$R/banco/banco.c" -o "$T/b.o"
  ld.lld -static -nostdlib -e _start -z muldefs --wrap=_Z17InvokeIndirectCpujP10CpuContext --unresolved-symbols=ignore-all --defsym=manejar_pitaya=pit_f_80006000 \
    --image-base=0x10000000 "$T"/cal/*.o "$T/base2.o" "$T/b.o" "$T/d.o" "$T/pit.o" "$T/puente.o" -o "$R/banco/salida/banco-$1"
  llvm-strip "$R/banco/salida/banco-$1"
done
ls -la "$R/banco/salida"
