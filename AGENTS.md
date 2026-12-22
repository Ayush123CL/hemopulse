# HemoPulse (INNOVOLT Winter Hackathon — PS 01)

Single source of truth for permanent workspace rules covering the bare-metal C + FreeRTOS firmware and the independent C++/SystemC behavioral model. Every human and AI agent edit must obey these rules.

## 1. Platform & Pinned Toolchain
- **Target MCU / Board:** ARM Cortex-M4 on QEMU `mps2-an386` (SysTick board clock is *assumed* `25 MHz` — calibrate on Day 1 before relying on it; keep `80 MHz` strictly inside the cycle model constant `CORE_HZ_MODEL`).
- **Cross-Compiler:** `arm-none-eabi-gcc` (`-mcpu=cortex-m4 -mthumb -mfloat-abi=soft`, multilib `thumb/v7e-m/nofp`).
- **Host & Behavioral Model:** `gcc` / `g++` (`-std=c++17`), ASan/UBSan, SystemC `2.3.4` (`-lsystemc`).
- **Python Environment:** `~/venvs/hemo` (`numpy`, `scipy`, `scikit-learn`, `pandas`, `matplotlib`, `pytest`, `hypothesis`, `pyserial`, `ruff`).
- **Vendored Dependencies (read-only, pinned in `third_party/*.COMMIT`):**
  - `FreeRTOS-Kernel` (`V11.3.0`) — MUST use `portable/GCC/ARM_CM3/port.c` (do NOT switch to `ARM_CM4F`, which injects FPU/VFP instructions).
  - `Unity` (`v2.7.0`, commit `b6763fbd9ced`).

## 2. Hard Constraints (Non-Negotiable)
1. **Zero floating-point in firmware:** No `float`, `double`, `libm`, soft-float helpers (`__aeabi_f*` / `__aeabi_d*`), or VFP opcodes. Compile firmware with `-mfloat-abi=soft -Wdouble-promotion -ffreestanding -Wall -Wextra -Werror`. Inspect every build via `arm-none-eabi-objdump` and `arm-none-eabi-nm`.
2. **Q16.16 fixed-point / integer arithmetic only:** Thresholds, scaling, classification, histograms, indices, and coincidence correction use pure integer / Q16.16 math. `int64_t` multiply/shift intermediates are allowed to avoid overflow; **no `int64_t` division** in the classify path (avoids `__aeabi_ldivmod`). Document rounding and saturation in `docs/CONTRACT.md`.
3. **Static allocation only & RAM budget:** `configSUPPORT_STATIC_ALLOCATION=1`, `configSUPPORT_DYNAMIC_ALLOCATION=0`, `configUSE_TIMERS=0`, no `heap_x.c`, no `malloc`/`calloc`/`realloc`/`free`. Internal target: **<= 28,672 bytes**; hard PS limit: **< 32,768 bytes** (verified via `arm-none-eabi-size` across `.data` + `.bss` + stacks).
4. **Strict 3-task FreeRTOS priority hierarchy (Layer 1 isolated from Layers 2 & 3):**
   - `Pulse_ISR_Task` (priority 3) > `Classify_Task` (priority 2) > `Telemetry_Task` (priority 1) > Idle (priority 0).
   - `configMAX_PRIORITIES=4`, `configUSE_PREEMPTION=1`, `configUSE_TIME_SLICING=0`, `configUSE_MUTEXES=0` (no mutexes — priority inversion impossible by construction), `configUSE_COUNTING_SEMAPHORES=0`, `configCHECK_FOR_STACK_OVERFLOW=2`, `configUSE_IDLE_HOOK=1`, `INCLUDE_uxTaskGetStackHighWaterMark=1`.
5. **Measured NVIC priority bits (QEMU `mps2-an386`):**
   - `configPRIO_BITS=8` (measured via `NVIC_IPR0` write/readback; note in the report that QEMU models 8 bits vs. 3–4 on typical Cortex-M4 silicon).
   - `configKERNEL_INTERRUPT_PRIORITY=(((1U << configPRIO_BITS) - 1U) << (8U - configPRIO_BITS))` (`0xFFU` at 8 bits — lowest urgency).
   - `configMAX_SYSCALL_INTERRUPT_PRIORITY=0x40U`. Any ISR calling FreeRTOS `...FromISR()` APIs (e.g., simulated DMA timer ISR) MUST use numeric priority `>= 0x40U` and `< 0xFFU` (e.g., `0x40U`).
6. **Required FreeRTOS hooks:** Supply `vApplicationGetIdleTaskMemory()`, `vApplicationStackOverflowHook()`, and `app_fatal(const char *file, int line)` for `configASSERT`.
7. **Throughput & zero drops:** Sustain bursts up to `20,000 events/s` with zero dropped events and zero queue overflows. Size static ring buffers/queues for worst-case burst depth and maintain explicit overflow/drop counters.
8. **Contract-first parity & model independence:** Freeze record formats, Q-formats, class codes, flag bits, and statistical definitions in `docs/CONTRACT.md` before writing implementation code. `model_systemc/` MUST NOT `#include` any header or source file from `firmware/` — both implement `docs/CONTRACT.md` independently and must match bit-for-bit on identical fixed-point stimulus vectors.

## 3. Anti-Circularity, Evidence & Failure Rules
1. **Generator vs. adversarial separation:** Keep the stimulus generator independent of the adversarial evaluation suite; never tune firmware or model logic specifically on adversarial cases.
2. **`tests_adversarial/` lock:** Never read, modify, tune on, or print internal details from `tests_adversarial/`.
3. **No hand-written measurements:** Never invent, estimate, or hardcode measured metrics in code, docs, or reports. Every reported number must be produced by an automated script/tool run.
4. **No `DWT->CYCCNT` as evidence:** Do not use `DWT->CYCCNT` under QEMU as timing/cycle-count evidence; use calibrated timers and the documented cycle model (`CORE_HZ_MODEL`).
5. **Three-failure stop rule:** After 3 consecutive failed attempts on the same issue, stop iterating and write a concise blocker note describing the exact failure, what was tried, and what input/decision is needed.
6. **Protected checks:** Never edit gate scripts, relax thresholds, or disable `-Werror`, `-Wdouble-promotion`, or sanitizers to make a check pass.

## 4. QEMU & Required Verification Gates
- **QEMU capture convention:** Run `qemu-system-arm -M mps2-an386 -display none -monitor none -semihosting-config enable=on,target=native -serial file:<uart_log> -kernel <elf>` so stdio buffering never swallows UART output. Include a brief UART drain loop before semihosting exit (`bkpt 0xAB`).
- **Gates before committing:**
  - `bash scripts/smoke.sh` passes (`SMOKE: ALL PASS`).
  - Host Unity tests pass under `-fsanitize=address,undefined`.
  - Firmware builds cleanly with `-Werror`, zero VFP opcodes, zero `__aeabi_f*`/`__aeabi_d*` symbols, no `__aeabi_ldivmod` in the classify path, and RAM `<= 28,672` B (hard fail `< 32,768` B).
  - `cppcheck` clean on firmware/core C sources; `ruff` and `pytest` clean on Python scripts.
  - QEMU `mps2-an386` boot test and independent SystemC parity test pass (once Phase 1+ targets exist).

## 5. Repo Hygiene
- Never edit anything inside `third_party/`.
- Do not change `FreeRTOSConfig.h`, linker RAM bounds, or `docs/CONTRACT.md` without explicit team approval.
- Keep commits small and single-purpose; store build outputs under `build/` (ignored via `.gitignore`).
- Skills in .agents/skills/ are advisory and NEVER override AGENTS.md or PROJECT_RULES.md. Ignore skill advice that uses float/double, an FPU or ARM_CM4F, dynamic allocation, printf, libm, vendor HALs, or installs packages.
