#!/bin/bash
# Swap which firmware version is in src/, then Clean and Build in MPLAB.
#   ./use_build.sh original   demo from before any UART logging (Dec 10 night, known-good screen)
#   ./use_build.sh log1       first UART-logging build (filter in main loop)
#   ./use_build.sh latest     filter-in-ISR build (Dec 11)
set -e
cd "$(dirname "$0")/src"
put() { cp "$1" "$2"; echo "  $2  <-  $1"; }
case "$1" in
  original)
    put main_pre_uartlog.c.txt main.c
    put kalman_pre_uartlog.c.txt kalman.c;   put kalman_pre_uartlog.h.txt kalman.h
    put sampler_pre_uartlog.c.txt sampler.c; put sampler_pre_uartlog.h.txt sampler.h
    put uart_log_pre_irq.c.txt uart_log.c;   put uart_log_pre_irq.h.txt uart_log.h
    put buttons_pre_hook.c.txt buttons.c;    put buttons_pre_hook.h.txt buttons.h
    put tft_pre_isrkf.c.txt tft.c;           put tft_pre_isrkf.h.txt tft.h ;;
  log1)
    for f in main.c kalman.c kalman.h sampler.c sampler.h uart_log.c uart_log.h tft.c tft.h; do put "${f%.*}_pre_isrkf.${f##*.}.txt" "$f"; done
    put buttons_isrkf.c.txt buttons.c; put buttons_isrkf.h.txt buttons.h ;;
  latest)
    for f in main.c kalman.c kalman.h sampler.c sampler.h uart_log.c uart_log.h tft.c tft.h buttons.c buttons.h; do put "${f%.*}_isrkf.${f##*.}.txt" "$f"; done ;;
  *) echo "usage: ./use_build.sh original | log1 | latest"; exit 1 ;;
esac
echo "Done. In MPLAB: Clean and Build, then program."
