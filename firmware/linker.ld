/*
 * HemoPulse — Linker Script for ARM Cortex-M4 on QEMU mps2-an386
 *
 * Enforces AGENTS.md & docs/CONTRACT.md static-only memory budget:
 *   - Internal target : <= 28,672 bytes (0x7000)
 *   - Hard PS limit   : <  32,768 bytes (0x8000)
 *   - Zero heap (no heap_x.c, no malloc/calloc/realloc/free)
 *
 * Do not modify RAM bounds without explicit team approval.
 */

ENTRY(Reset_Handler)

MEMORY
{
    ROM (rx)  : ORIGIN = 0x00000000, LENGTH = 512K
    RAM (rwx) : ORIGIN = 0x20000000, LENGTH = 32K
}

_HP_RAM_TARGET     = 28672;
_HP_RAM_HARD_LIMIT = 32768;
_Min_Stack_Size    = 2048;   /* MSP exception / ISR stack (CONTRACT.md §7) */

SECTIONS
{
    .text :
    {
        . = ALIGN(4);
        KEEP(*(.vectors))
        *(.text)
        *(.text*)
        *(.rodata)
        *(.rodata*)
        . = ALIGN(4);
        _etext = .;
    } > ROM

    /* Initialized data stored in ROM, copied to RAM by Reset_Handler */
    _sidata = LOADADDR(.data);
    .data :
    {
        . = ALIGN(8);
        _sdata = .;
        *(.data)
        *(.data*)
        . = ALIGN(8);
        _edata = .;
    } > RAM AT > ROM

    /* Zero-initialized static RAM (buffers, TCBs, task stacks, counters) */
    .bss (NOLOAD) :
    {
        . = ALIGN(8);
        _sbss = .;
        *(.bss)
        *(.bss*)
        *(COMMON)
        . = ALIGN(8);
        _ebss = .;
    } > RAM

    /* Main/ISR stack (MSP) — zero heap allowed */
    .stack (NOLOAD) :
    {
        . = ALIGN(8);
        _sstack = .;
        . = . + _Min_Stack_Size;
        . = ALIGN(8);
        _estack = .;
    } > RAM

    _ram_used = _estack - ORIGIN(RAM);

    ASSERT(_ebss <= _sstack,
           "HemoPulse: .bss overlaps MSP stack")
    ASSERT(_ram_used <= _HP_RAM_TARGET,
           "HemoPulse: RAM usage exceeds internal target (28,672 B)")
    ASSERT(_ram_used < _HP_RAM_HARD_LIMIT,
           "HemoPulse: RAM usage exceeds hard PS limit (< 32,768 B)")

    /DISCARD/ :
    {
        *(.ARM.exidx*)
        *(.ARM.extab*)
        *(.comment)
        *(.note*)
    }
}
