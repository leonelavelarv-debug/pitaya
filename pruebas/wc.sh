# Compila rt/wiicompiled.cpp para las pruebas: wc.sh <WiiCompiled> <carpeta de salida>
WC="$1"; T="$2"; cd "$(dirname "${BASH_SOURCE[0]}")/.."
mkdir -p "$T/enc/bits" "$T/enc/gnu"
printf '#define __WORDSIZE 64\n#define __WORDSIZE_TIME64_COMPAT32 0\n#define __SYSCALL_WORDSIZE 64\n' > "$T/enc/bits/wordsize.h"
for f in stubs stubs-32 stubs-64; do : > "$T/enc/gnu/$f.h"; done
V="$(ls /usr/include/c++ | sort -V | tail -1)"; H="$(gcc -dumpmachine)"
clang++ --target=aarch64-linux-gnu -mcpu=cortex-a53 -fno-pic -fno-stack-protector -U_FORTIFY_SOURCE -mno-outline-atomics -I"$T/enc" -isystem "/usr/include/c++/$V" -isystem "/usr/include/$H/c++/$V" -isystem "/usr/include/$H" \
  -std=c++20 -O2 -ffp-contract=off -DPIT_PRUEBA -DTARGET_PC -DMKW_TRANSLATED_GUEST_REGION=0 -I"$WC/runtime/include" -I"$WC/runtime/src" -c rt/wiicompiled.cpp -o "$T/wiicompiled.o"
clang --target=aarch64-linux-gnu -c pruebas/motor.S -o "$T/motor.o"
