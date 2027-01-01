#!/usr/bin/env bash
# Las mismas funciones en C, traducidas por Pitaya y al estilo de WiiCompiled (banco de biznaga-skyward, con
# páginas de 4 KiB y decimales compactos). Compara la memoria final, las instrucciones y los ciclos que
# llvm-mca calcula para el Cortex-A53.
#   BIZNAGA=/ruta/biznaga-skyward WC=/ruta/WiiCompiled bash pruebas/comparar.sh [clases]
set -euo pipefail
R="$(cd "$(dirname "$0")/.." && pwd)"; N="${1:-8}"
T="$(mktemp -d)"; [ -n "${GUARDA:-}" ] && echo "$T" || trap 'rm -rf "$T"' EXIT
source "$R/pruebas/piezas.sh"
g++ -std=c++17 -O2 -ffp-contract=off -pthread -w "$R/pruebas/comparar.cpp" "$R/src/ppc.cpp" "$R/src/orden.cpp" "$R/src/elf.cpp" "$R/src/imagen.cpp" "$R/src/traducir.cpp" "$R/rt/interprete.cpp" -o "$T/comparar"
for m in "0 guardar" "0 fallo" "0x1000000000 guardar"; do
  set -- $m
  "$T/pitaya" "$T/ppc.elf" -o "$T/pit.o" --simbolos "$T/simbolos.txt" --base "$1" --io "$2" > "$T/pit.log"
  ld.lld -static -e pit_entrar --image-base=0x7E00000000 -o "$T/pit.elf" "$T/pit.o" "$T/puente.o" "$T/ganchos.o"
  tam() { llvm-nm -S --defined-only "$1" | python3 -c "import sys; print(sum(int(l.split()[1],16) for l in sys.stdin if len(l.split())==4 and l.split()[3].startswith('$2'+'8001')))"; }
  echo "base $1, --io $2: las funciones ocupan $(tam "$T/wc.elf" func_) bytes antes y $(tam "$T/pit.elf" pit_f_) con Pitaya"; "$T/comparar" "$T" "$N" "$1"
  for x in wc pit; do
    cut -c1-8 "$T/$x.traza" | sed 's/^/.inst 0x/' > "$T/$x.s"
    llvm-mc --triple=aarch64 -filetype=obj "$T/$x.s" -o "$T/$x.t.o"
    llvm-objdump -d --no-show-raw-insn --no-leading-addr "$T/$x.t.o" | sed -n '/\.text/,$p' | grep -P '^\s+\S' | sed -E 's/<.*>//; s/\b(bl?|cbn?z|b\.[a-z]+)(\s.*)?\s0x[0-9a-f]+\s*$/nop/; s/^\s*(b|bl|cbz|cbnz|tbz|tbnz|b\..*|ret|br|blr|adr|adrp)\b.*/nop/; s/\s*\/\/.*//' > "$T/$x.mca"
    printf '  %-4s %s\n' "$x" "$(llvm-mca -mtriple=aarch64 -mcpu=cortex-a53 -iterations=1 -resource-pressure=false -instruction-info=false "$T/$x.mca" 2>"$T/mca.err" | grep -E '^(Instructions|Total Cycles)' | tr -s ' ' | tr '\n' ' ')"
  done
done
