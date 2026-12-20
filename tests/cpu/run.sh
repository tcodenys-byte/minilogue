#!/bin/sh
# Differential test of the Cortex-M4 interpreter (core/arm/cm4.h): the same C functions are compiled for
# Cortex-M4 (run in the interpreter) and for the host (run natively), and the results compared.
# Needs arm-none-eabi-gcc (Linux: apt install gcc-arm-none-eabi). Run from this folder.
set -e
arm-none-eabi-gcc -mcpu=cortex-m4 -mthumb -mfpu=fpv4-sp-d16 -mfloat-abi=hard -O2 -ffunction-sections -nostdlib -T link.ld -Wl,--gc-sections -Wl,-e,0 fns.c -lm -lgcc -o fns.elf
arm-none-eabi-objcopy -O binary fns.elf fns.bin
arm-none-eabi-nm fns.elf | grep -E " T (f_|g_)" > syms.txt
cc -O2 -c fns.c -o fns_host.o
c++ -std=c++17 -O2 -I../../core/arm harness.cpp fns_host.o -o harness -lm
./harness
