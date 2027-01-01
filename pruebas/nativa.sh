#!/usr/bin/env bash
# pruebas/programa.c compilado de varias maneras, traducido, y comparado con la ejecución en la PC.
set -euo pipefail
R="$(cd "$(dirname "$0")/.." && pwd)"; T="$(mktemp -d)"; trap 'rm -rf "$T"' EXIT
g++ -std=c++17 -O2 -pthread "$R"/src/*.cpp -o "$T/pitaya"
for f in rt/puente pruebas/ganchos; do clang --target=aarch64-linux-gnu -c "$R/$f.S" -o "$T/$(basename $f).o"; done
clang -O1 -ffp-contract=off -fno-strict-aliasing -fwrapv -mfma -w -c "$R/pruebas/programa.c" -o "$T/pc.o"
g++ -std=c++17 -O2 -ffp-contract=off -w "$R/pruebas/nativa.cpp" "$R/rt/interprete.cpp" "$R/src/ppc.cpp" "$R/src/imagen.cpp" "$T/pc.o" -o "$T/nativa"
printf 'SECTIONS { . = 0x80005000; .text : { *(.text.programa) *(.text*) } . = 0x80100000; .rodata : { *(.rodata*) *(.sdata*) *(.data*) } .bss : { *(.sbss*) *(.bss*) *(COMMON) } /DISCARD/ : { *(.comment) *(.eh_frame*) } }' > "$T/p.ld"
mal=0
for o in "-O0" "-O1" "-O2" "-Os" "-O3 -funroll-loops" "-O2 -fno-jump-tables"; do
  clang --target=powerpc-unknown-eabi -mcpu=750 $o -DPPC -ffreestanding -fno-builtin -fno-pic -mhard-float -ffp-contract=off -fno-strict-aliasing -fwrapv -ffunction-sections -w -c "$R/pruebas/programa.c" -o "$T/p.o"
  ld.lld -T "$T/p.ld" -e programa "$T/p.o" -o "$T/prog.elf"
  llvm-nm "$T/prog.elf" | awk 'tolower($2)=="t" {print $3 " = .text:0x" toupper($1) "; // type:function size:0x0"}' > "$T/s.txt"
  for b in 0 0x1000000000; do
    "$T/pitaya" "$T/prog.elf" -o "$T/pit.o" --simbolos "$T/s.txt" --base $b > "$T/log"
    ld.lld -static -e pit_entrar --image-base=0x7E00000000 -o "$T/pit.elf" "$T/pit.o" "$T/puente.o" "$T/ganchos.o"
    printf '  %-24s base %-13s ' "$o" $b; "$T/nativa" "$T" $b || mal=1
  done
done
exit $mal
