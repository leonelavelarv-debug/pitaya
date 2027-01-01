#!/bin/bash
# Mide los dos traductores en la consola. El resultado queda en pitaya/resultado.txt, junto a este archivo.
cd "$(dirname "$0")/pitaya" || exit 1
chmod +x banco-64 banco-0
{
  date; uname -rm
  cat /sys/devices/system/cpu/cpu0/cpufreq/scaling_governor /sys/devices/system/cpu/cpu0/cpufreq/scaling_cur_freq 2>/dev/null
  echo "== memoria donde la pone WiiCompiled"; ./banco-64; echo "salida $?"
  echo "== memoria en la dirección de la Wii"; ./banco-0; echo "salida $?"
} > resultado.txt 2>&1
sync
