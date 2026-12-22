#!/usr/bin/env bash
set -uo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"; TMP="$(mktemp -d)"; FAIL=0
ok(){  printf '  [PASS] %-20s %s\n' "$1" "$2"; }
bad(){ printf '  [FAIL] %-20s %s\n' "$1" "$2"; FAIL=1; }
chk(){ local n="$1"; shift; local o; if o="$("$@" 2>&1 | head -n1)" && [ -n "$o" ]; then ok "$n" "$o"; else bad "$n" "missing"; fi; }

echo "== versions =="
chk gcc        gcc --version
chk g++        g++ --version
chk make       make --version
chk cmake      cmake --version
chk arm-gcc    arm-none-eabi-gcc --version
chk arm-nm     arm-none-eabi-nm --version
chk arm-objdump arm-none-eabi-objdump --version
chk arm-size   arm-none-eabi-size --version
chk gdb-multi  gdb-multiarch --version
chk qemu       qemu-system-arm --version
chk cppcheck   cppcheck --version
chk bear       bear --version
chk python     python3 --version
python3 -c "import numpy,scipy,sklearn,pandas,matplotlib,pytest,hypothesis,serial;print('numpy',numpy.__version__,'scipy',scipy.__version__,'sklearn',sklearn.__version__,'pytest',pytest.__version__)" \
  && ok pypkgs "ok" || bad pypkgs "import failed (venv active?)"

echo "== machine / multilib / vendored deps =="
qemu-system-arm -M help | grep -q mps2-an386 && ok qemu-an386 "mps2-an386 present" || bad qemu-an386 "machine missing"
ML="$(arm-none-eabi-gcc -mcpu=cortex-m4 -mthumb -mfloat-abi=soft -print-multi-directory)"
[ "$ML" = "thumb/v7e-m/nofp" ] && ok multilib "$ML" || bad multilib "got '$ML' (expected thumb/v7e-m/nofp)"
[ -f "$ROOT/third_party/FreeRTOS-Kernel/portable/GCC/ARM_CM3/port.c" ] && ok freertos "$(cat "$ROOT/third_party/FreeRTOS-Kernel.COMMIT" 2>/dev/null | cut -c1-12)" || bad freertos "ARM_CM3 port missing"
[ -f "$ROOT/third_party/Unity/src/unity.c" ] && ok unity "present" || bad unity "missing"

echo "== host sanitizers =="
cat > "$TMP/s.c" <<'EOF'
#include <stdio.h>
#include <stdint.h>
int main(void){ volatile int32_t a = 1000; printf("SAN_OK %d\n", (int)(a*a)); return 0; }
EOF
gcc -fsanitize=address,undefined -g "$TMP/s.c" -o "$TMP/s" && "$TMP/s" | grep -q SAN_OK && ok asan-ubsan "runs" || bad asan-ubsan "failed"

echo "== SystemC =="
cat > "$TMP/sc.cpp" <<'EOF'
#include <systemc.h>
int sc_main(int, char**) { sc_start(1, SC_NS); std::cout << "SC_OK " << sc_version() << std::endl; return 0; }
EOF
g++ -std=c++17 "$TMP/sc.cpp" -o "$TMP/sc" -lsystemc -lm 2>"$TMP/sc.err" \
  && "$TMP/sc" | grep -q SC_OK && ok systemc "$("$TMP/sc" | head -n1)" || { bad systemc "build/run failed"; head -n3 "$TMP/sc.err"; }

echo "== bare-metal boot on mps2-an386 =="
cat > "$TMP/link.ld" <<'EOF'
ENTRY(Reset_Handler)
MEMORY { ROM (rx) : ORIGIN = 0x00000000, LENGTH = 512K
         RAM (rwx): ORIGIN = 0x20000000, LENGTH = 32K }
_estack = ORIGIN(RAM) + LENGTH(RAM);
SECTIONS { .text : { KEEP(*(.vectors)) *(.text*) *(.rodata*) } > ROM
           /DISCARD/ : { *(.ARM.exidx*) *(.comment) } }
EOF
cat > "$TMP/start.c" <<'EOF'
#include <stdint.h>
#define UART_DATA    (*(volatile uint32_t*)0x40004000u)
#define UART_CTRL    (*(volatile uint32_t*)0x40004008u)
#define UART_BAUDDIV (*(volatile uint32_t*)0x40004010u)
#define NVIC_IPR0    (*(volatile uint32_t*)0xE000E400u)
extern uint32_t _estack;
void Reset_Handler(void);
__attribute__((section(".vectors"), used))
void (*const vt[])(void) = { (void (*)(void))&_estack, Reset_Handler };
static void put(const char *s){ while(*s) UART_DATA = (uint8_t)*s++; }
static void semi_exit(void){
  register uint32_t r0 __asm__("r0") = 0x18u;
  register uint32_t r1 __asm__("r1") = 0x20026u;
  __asm__ volatile("bkpt 0xAB" :: "r"(r0), "r"(r1) : "memory");
}
void Reset_Handler(void){
  UART_BAUDDIV = 16u; UART_CTRL = 1u;
  NVIC_IPR0 = 0xFFFFFFFFu;
  uint32_t v = NVIC_IPR0 & 0xFFu; uint32_t n = 0u;
  while (v) { n += (v >> 7) & 1u; v = (v << 1) & 0xFFu; }
  put("PRIO_BITS="); UART_DATA = (uint8_t)('0' + n); put("\nSMOKE_OK\n");
  for (volatile uint32_t i = 0; i < 200000u; i++) {} semi_exit(); for(;;){}
}
EOF
CPU="-mcpu=cortex-m4 -mthumb -mfloat-abi=soft"
arm-none-eabi-gcc $CPU -Os -ffreestanding -nostdlib -Wall -Wextra -Werror -Wdouble-promotion \
  -T "$TMP/link.ld" "$TMP/start.c" -o "$TMP/smoke.elf" 2>"$TMP/cc.err" && ok arm-build "built" || { bad arm-build "compile/link failed"; head -n5 "$TMP/cc.err"; }
if [ -f "$TMP/smoke.elf" ]; then
  touch "$TMP/uart.txt"
  timeout 10 qemu-system-arm -M mps2-an386 -display none -monitor none \
    -semihosting-config enable=on,target=native \
    -serial "file:$TMP/uart.txt" -kernel "$TMP/smoke.elf" 2>"$TMP/q.err"
  QRC=$?
  OUT="$(tr -d '\r' < "$TMP/uart.txt")"
  if grep -q SMOKE_OK <<< "$OUT"; then
    ok qemu-boot "$(grep PRIO_BITS <<< "$OUT")  -> copy into configPRIO_BITS"
  else
    bad qemu-boot "rc=$QRC out='$(echo "$OUT" | head -c 120)' err='$(head -c 120 "$TMP/q.err")'"
  fi
  arm-none-eabi-objdump -d "$TMP/smoke.elf" | grep -qP '\tv[a-z]+(\.[a-z0-9]+)?\t' \
    && bad no-vfp "VFP opcode found" || ok no-vfp "none"
fi
rm -rf "$TMP"
[ "$FAIL" = 0 ] && echo "SMOKE: ALL PASS" || { echo "SMOKE: FAILURES"; exit 1; }
