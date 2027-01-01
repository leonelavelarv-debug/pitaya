# Compila rt/wiicompiled.cpp para las pruebas: wc.sh <WiiCompiled> <carpeta de salida>
WC="$1"; T="$2"; cd "$(dirname "${BASH_SOURCE[0]}")/.."
mkdir -p "$T/enc/bits" "$T/enc/gnu" "$T/enc/sys"
# Las cabeceras de esta PC son de x86: esta parte se pone como en ARM64.
cat > "$T/enc/sys/ucontext.h" <<'C'
#pragma once
typedef struct { unsigned long long fault_address, regs[31], sp, pc, pstate; } mcontext_t;
typedef struct ucontext_t { unsigned long uc_flags; struct ucontext_t* uc_link; stack_t uc_stack; sigset_t uc_sigmask; mcontext_t uc_mcontext; } ucontext_t;
C
printf '#define __WORDSIZE 64\n#define __WORDSIZE_TIME64_COMPAT32 0\n#define __SYSCALL_WORDSIZE 64\n' > "$T/enc/bits/wordsize.h"
for f in stubs stubs-32 stubs-64; do : > "$T/enc/gnu/$f.h"; done
V="$(ls /usr/include/c++ | sort -V | tail -1)"; H="$(gcc -dumpmachine)"
clang++ --target=aarch64-linux-gnu -mcpu=cortex-a53 -fno-pic -fno-stack-protector -U_FORTIFY_SOURCE -mno-outline-atomics -I"$T/enc" -isystem "/usr/include/c++/$V" -isystem "/usr/include/$H/c++/$V" -isystem "/usr/include/$H" \
  -std=c++20 -O2 -ffp-contract=off -DPIT_PRUEBA -DTARGET_PC -DMKW_TRANSLATED_GUEST_REGION=0 -I"$WC/runtime/include" -I"$WC/runtime/src" -c rt/wiicompiled.cpp -o "$T/wiicompiled.o"
clang --target=aarch64-linux-gnu -c pruebas/motor.S -o "$T/motor.o"; clang --target=aarch64-linux-gnu -c rt/wiicompiled.S -o "$T/salidas.o"
# Y las cuentas del runtime, para compararlas en la PC (pruebas/motor_cuentas.cpp).
clang++ -std=c++20 -O1 -w -mfma -msse4.1 -ffp-contract=off -fno-pie -no-pie -fuse-ld=lld -ffunction-sections -fdata-sections -Wl,--gc-sections -DTARGET_PC -DMKW_TRANSLATED_GUEST_REGION=0 \
  -I"$WC/runtime/include" -I"$WC/runtime/src" pruebas/motor_cuentas.cpp rt/interprete.cpp src/ppc.cpp "$WC/runtime/src/ppc_quantized.cpp" -o "$T/cuentas"
