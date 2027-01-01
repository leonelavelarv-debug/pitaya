# Piezas comunes de comparar.sh y banco/construir.sh. Espera R, N y T.
: "${BIZNAGA:?falta BIZNAGA=/ruta/biznaga-skyward}" "${WC:?falta WC=/ruta/WiiCompiled}"
B="$BIZNAGA/plataforma/pruebas/banco"
# --- A: como ahora ---
python3 "$B/generar.py" "$N" "$T/gen" >/dev/null
# El generador del banco mezcla parejas y escalares, y sus cuentas salen mal. Aquí los decimales van
# siempre como escalares, que es lo más favorable para WiiCompiled: ninguna conversión de por medio.
sed -i 's|^#include "guest_abi/guest_abi.h"|&\n#define PPC_PsFromScalarInline(x) (x)\n#define PPC_PsToScalarInline(x) (x)|' "$T"/gen/shard_*.cpp
python3 "$BIZNAGA/plataforma/orden.py" fragmentos "$T/gen/orden.txt" --shards "$T/gen/shards.cmake" -o "$T/cal" >/dev/null
mkdir -p "$T/enc/bits" "$T/enc/gnu"
printf '#define __WORDSIZE 64\n#define __WORDSIZE_TIME64_COMPAT32 0\n#define __SYSCALL_WORDSIZE 64\n' > "$T/enc/bits/wordsize.h"
for f in stubs stubs-32 stubs-64; do : > "$T/enc/gnu/$f.h"; done
V="$(ls /usr/include/c++ | sort -V | tail -1)"; H="$(gcc -dumpmachine)"
ARM="--target=aarch64-linux-gnu -mcpu=cortex-a53 -fno-pic -fno-pie -fno-stack-protector -U_FORTIFY_SOURCE -mno-outline-atomics -I$T/enc -I$T/gen -isystem /usr/include/c++/$V -isystem /usr/include/$H/c++/$V -isystem /usr/include/$H"
TR="-std=c++17 -I$WC/runtime/include -I$WC/runtime/src -DTARGET_PC -DMKW_TRANSLATED_GUEST_REGION=0 -fno-fast-math -ffp-contract=off -fno-slp-vectorize -w -mllvm -hot-cold-split=true -ffunction-sections -Os -mllvm -inline-threshold=225 -DMKW_GUEST_FLAT_FIXED_PAGE_SIZE=1 -include $BIZNAGA/biznaga/include/biznaga_decimales.h"
for f in "$T"/cal/*.cpp; do clang++ $ARM $TR -c "$f" -o "$f.o"; done
clang++ $ARM -std=c++17 -O2 -ffp-contract=off -w -DTARGET_PC -DMKW_TRANSLATED_GUEST_REGION=0 -I"$WC/runtime/include" -c "$B/base.cpp" -o "$T/base.o"
# solo para el emulador
ld.lld -static -nostdlib -e principal -z muldefs --wrap=_Z17InvokeIndirectCpujP10CpuContext --unresolved-symbols=ignore-all -z max-page-size=4096 --image-base=0x10000000 "$T"/cal/*.o "$T/base.o" -o "$T/wc.elf"
# --- B: Pitaya ---
P="--target=powerpc-unknown-eabi -mcpu=750 -O2 -ffreestanding -fno-builtin -fno-pic -mhard-float -fno-jump-tables -fno-vectorize -fno-slp-vectorize -fno-unroll-loops -ffunction-sections -w"
L="$T/p.ld"; echo 'SECTIONS {' > "$L"
printf '. = 0x80005000; .a1 : { *(.text.aux_) } . = 0x80005400; .a2 : { *(.text.aviso_) } . = 0x80005800; .a3 : { *(.text.raiz_) } . = 0x80006000; .m : { *(.text.manejar) }\n' >> "$L"
for k in $(seq 1 "$N"); do
  clang $P -DK="$k" -c "$B/nucleos.c" -o "$T/n$k.o"
  i=0; for f in lista estado mover matriz choque despacho copia grupo; do printf '. = %s; .k%d_%s : { *n%d.o(.text.%s) }\n' "$((0x80010000 + (k-1)*0x2000 + i*0x400))" "$k" "$f" "$k" "$f" >> "$L"; i=$((i+1)); done
  llvm-objcopy --prefix-symbols="k${k}_" "$T/n$k.o"
  for s in AUX:0x80005000 AVISO:0x80005400 RAIZ:0x80005800; do echo "k${k}_${s%:*} = ${s#*:};" >> "$T/sim.ld"; done
done
printf '. = 0x80700000; .rodata : { *(.rodata*) *(.sdata*) *(.data*) } /DISCARD/ : { *(.comment) *(.eh_frame*) } }\n' >> "$L"
cat "$T/sim.ld" >> "$L"
cat > "$T/m.c" <<'C'
typedef unsigned u;
void manejar(u vueltas, int M, int CLASES) {
  static const int F[4] = {5, 7, 0, 2};
  for (u v = 0; v < vueltas; v++) for (int i = 0; i < M; i++) { u b = 0x80010000u + (i % CLASES) * 0x2000u;
    for (int f = 0; f < 4; f++) ((void (*)(u, int))(b + F[f] * 0x400))(0x80A00000u + i * 0x100, v & 7); }
}
C
clang $P -c "$T/m.c" -o "$T/m.o"
(cd "$T" && ld.lld -T p.ld -e manejar m.o n*.o -o ppc.elf)
llvm-objcopy -O binary -j .rodata "$T/ppc.elf" "$T/datos.bin"
llvm-nm "$T/ppc.elf" | awk '$2=="T" {print $3 " = .text:0x" toupper($1) "; // type:function size:0x0"}' > "$T/simbolos.txt"
g++ -std=c++17 -O2 -pthread "$R"/src/*.cpp -o "$T/pitaya"
clang --target=aarch64-linux-gnu -c "$R/rt/puente.S" -o "$T/puente.o"; clang --target=aarch64-linux-gnu -c "$R/pruebas/ganchos.S" -o "$T/ganchos.o"
