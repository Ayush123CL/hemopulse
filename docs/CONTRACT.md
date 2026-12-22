# HemoPulse Data & System Contract

- **Version:** `1.0.2` (frozen prior to implementation; concrete gate thresholds pinned)
- **Project:** HemoPulse — INNOVOLT Winter Hackathon (PS 01)
- **Scope:** Authoritative interface, fixed-point arithmetic, record format, memory budget, FreeRTOS task architecture, throughput, and C++/SystemC behavioral equivalence contract.
- **Change Policy:** Do not modify this file without explicit team approval (see [AGENTS.md](../AGENTS.md)).

---

## 1. Governance & Non-Negotiable Constraints

1. **Contract-first parity & model independence:**
   - `firmware/` and `model_systemc/` implement this contract independently.
   - `model_systemc/` **MUST NOT** `#include` any header or source file from `firmware/`.
   - Both implementations must produce **bit-for-bit identical** algorithmic outputs when fed identical fixed-point stimulus vectors.
2. **Anti-circularity & evaluation lock:**
   - The stimulus generator stays independent of the adversarial evaluation suite.
   - Firmware and model logic must never be tuned on adversarial cases.
   - `tests_adversarial/` is locked: never read, modify, tune on, or print internal details from it.
3. **Evidence rules:**
   - No hand-written measurements anywhere in code, docs, or reports; all reported metrics must come from automated tool/script runs.
   - Do not use `DWT->CYCCNT` under QEMU as timing or cycle-count evidence. Use calibrated timers and the documented cycle model (`CORE_HZ_MODEL`).
4. **Zero floating-point in firmware:**
   - No `float`, `double`, `libm`, soft-float helpers (`__aeabi_f*` / `__aeabi_d*`), or VFP opcodes anywhere in firmware.
   - Firmware compiles with `arm-none-eabi-gcc -mcpu=cortex-m4 -mthumb -mfloat-abi=soft -Wdouble-promotion -ffreestanding -Wall -Wextra -Werror` (multilib `thumb/v7e-m/nofp`).
   - FreeRTOS V11.3.0 uses `portable/GCC/ARM_CM3/port.c` (never `ARM_CM4F`).
5. **Static allocation only:**
   - No `heap_x.c`, no `malloc`/`calloc`/`realloc`/`free`.
   - `configSUPPORT_STATIC_ALLOCATION = 1`, `configSUPPORT_DYNAMIC_ALLOCATION = 0`, `configUSE_TIMERS = 0`.
   - Total RAM (`.data` + `.bss` + task stacks + main stack) must meet **<= 28,672 bytes** internal target and **< 32,768 bytes** hard PS limit.

---

## 2. Platform, Clocks & Interrupt Constants

| Constant | Value | Meaning / Note |
| :--- | :--- | :--- |
| Target board | QEMU `mps2-an386` | ARM Cortex-M4 (no FPU / soft-ABI) |
| `SYS_TICK_HZ_ASSUMED` | `25,000,000 U` | Assumed QEMU SysTick / CPU clock (`configCPU_CLOCK_HZ`); **calibrate on Day 1** before relying on it for wall-clock timing |
| `CORE_HZ_MODEL` | `80,000,000 U` | Cycle-model reference frequency only; never placed in `FreeRTOSConfig.h` |
| `configTICK_RATE_HZ` | `1,000 U` | 1 ms FreeRTOS tick |
| `configPRIO_BITS` | `8` | Measured via `NVIC_IPR0` write/readback on QEMU `mps2-an386` (note: typical Cortex-M4 silicon implements 3–4 bits) |
| `configKERNEL_INTERRUPT_PRIORITY` | `0xFFU` | `(((1U << configPRIO_BITS) - 1U) << (8U - configPRIO_BITS))` — lowest urgency |
| `configMAX_SYSCALL_INTERRUPT_PRIORITY` | `0x40U` | Bit 0 clear as required by FreeRTOS V11.3.0 when 8 priority bits are implemented |
| ISR `FromISR` priority range | `0x40U` .. `0xFEU` | Every ISR calling FreeRTOS `...FromISR()` APIs must use numeric priority `>= 0x40U` and `< 0xFFU` (recommended: `0x40U`) |

---

## 3. Fixed-Point Arithmetic (`Q16.16`)

### 3.1 Representation

- **Canonical fixed-point type:** `typedef int32_t hp_q16_t;` (signed **Q16.16** two's-complement).
- **Scale factor:** `HP_Q16_ONE = 65536` (`1 << 16`).
- **Half-LSB constant:** `HP_Q16_HALF = 32768` (`1 << 15`).
- **Resolution (1 LSB):** `2^-16` (exact binary fraction).
- **Representable range:** `[HP_Q16_MIN, HP_Q16_MAX] = [INT32_MIN, INT32_MAX] = [-2147483648, +2147483647]` (i.e., `[-32768.0, +32767.99998474121...]`).
- **Permitted intermediates:** `int64_t` and `uint64_t` are allowed for multiply, accumulate, and shift intermediates to prevent overflow.
- **Prohibited in classify path:** **No `int64_t` / `uint64_t` division** anywhere in the classify path (prevents linking `__aeabi_ldivmod`). Verify via `arm-none-eabi-nm` and `arm-none-eabi-objdump`.

### 3.2 Exact Rounding, Shifting & Saturation Rules

All operations below must be implemented identically in C (`firmware/`) and C++/SystemC (`model_systemc/`) without relying on implementation-defined signed right shifts or signed overflow:

1. **Saturating Add (`hp_q16_add_sat(a, b)`):**
   - Compute `int64_t sum = (int64_t)a + (int64_t)b;`.
   - If `sum > INT32_MAX`, return `INT32_MAX` and signal saturation (`HP_FLAG_SATURATED`).
   - If `sum < INT32_MIN`, return `INT32_MIN` and signal saturation (`HP_FLAG_SATURATED`).
   - Otherwise return `(int32_t)sum`.

2. **Saturating Subtract (`hp_q16_sub_sat(a, b)`):**
   - Compute `int64_t diff = (int64_t)a - (int64_t)b;`.
   - Clamp identically to `[INT32_MIN, INT32_MAX]` and signal `HP_FLAG_SATURATED` on clamp.

3. **Saturating Multiply (`hp_q16_mul_sat(a, b)`):**
   - Compute `int64_t prod = (int64_t)a * (int64_t)b;` (max magnitude is `2^62`, so `prod` never overflows `int64_t`).
   - Record `bool neg = (prod < 0);`.
   - Compute unsigned magnitude: `uint64_t mag = neg ? ((uint64_t)(-(prod + 1)) + 1ULL) : (uint64_t)prod;`.
   - Round half away from zero: `mag += (1ULL << 15);`.
   - Unsigned shift: `mag >>= 16;` (always well-defined on all hosts and targets).
   - Saturate:
     - If `!neg && mag > (uint64_t)INT32_MAX`: signal `HP_FLAG_SATURATED`, return `INT32_MAX`.
     - If `neg && mag >= 0x80000000ULL`: if `mag > 0x80000000ULL`, signal `HP_FLAG_SATURATED`; return `INT32_MIN`.
   - Otherwise return `neg ? -(int32_t)mag : (int32_t)mag`.

4. **Division-Free Scaling in Classify Path (`hp_q16_div_recip_sat(num, recip_q16)`):**
   - Ratios in the classify path **must** multiply by a precomputed Q16.16 reciprocal constant (`hp_q16_mul_sat(num, recip_q16)`) or right-shift by a compile-time power of two.
   - If a denominator is zero or invalid before a ratio/index step, return `0` and set `HP_FLAG_DIV_GUARD`.

5. **Unsigned Right Shift Scaling for Non-Negative Magnitudes:**
   - Power-of-two scaling on non-negative values uses `(uint32_t)` or `(uint64_t)` shifts.
   - Signed division/rounding for telemetry averages (outside the classify path) uses magnitude-based round-half-away-from-zero: `(mag + (den / 2U)) / den`, returning `0` with `HP_FLAG_DIV_GUARD` if `den == 0U`.

---

## 4. Canonical Record Formats

All records are **little-endian**, fixed-width (`<stdint.h>`), use **no bit-fields**, and contain **zero implicit padding**. Both C and C++/SystemC implementations must assert struct sizes with `_Static_assert` / `static_assert`.

### 4.1 Raw Pulse Event — `hp_pulse_event_t` (20 bytes, 4-byte aligned)

| Offset | Size | Type | Field | Description |
| ---: | ---: | :--- | :--- | :--- |
| 0 | 4 | `uint32_t` | `seq` | Monotonic event sequence number (wraps mod `2^32`) |
| 4 | 4 | `uint32_t` | `timestamp_us` | Event timestamp in microseconds (wraps mod `2^32`) |
| 8 | 4 | `int32_t` | `ch_a_q16` | Primary calibrated cell-volume channel in femtoliters (`fL`, Q16.16; `1.0 fL = 65536`) |
| 12 | 4 | `int32_t` | `ch_b_q16` | Secondary normalized optical / side-scatter channel (dimensionless Q16.16) |
| 16 | 2 | `uint16_t` | `width_us` | Pulse duration above detection threshold (microseconds) |
| 18 | 2 | `uint16_t` | `flags` | Input flag bitmask (`HP_EVT_FLAG_*`) |

**Input event flags (`uint16_t`):**

| Macro | Value | Meaning |
| :--- | :--- | :--- |
| `HP_EVT_FLAG_NONE` | `0x0000U` | No flags set |
| `HP_EVT_FLAG_SAT_CH_A` | `0x0001U` | Front-end / ADC saturation on channel A |
| `HP_EVT_FLAG_SAT_CH_B` | `0x0002U` | Front-end / ADC saturation on channel B |
| `HP_EVT_FLAG_BASELINE_DRIFT` | `0x0004U` | Front-end baseline drift warning |
| `HP_EVT_FLAG_COINC_HINT` | `0x0008U` | Front-end multi-peak / overlap hint |
| Reserved | `0x0010U`–`0x8000U` | Must be `0U` |

### 4.2 Classified Event Record — `hp_class_record_t` (16 bytes, 4-byte aligned)

| Offset | Size | Type | Field | Description |
| ---: | ---: | :--- | :--- | :--- |
| 0 | 4 | `uint32_t` | `seq` | Verbatim copy of input `hp_pulse_event_t.seq` |
| 4 | 4 | `uint32_t` | `timestamp_us` | Verbatim copy of input `hp_pulse_event_t.timestamp_us` |
| 8 | 4 | `int32_t` | `metric_q16` | Primary volume metric copied verbatim from `hp_pulse_event_t.ch_a_q16` (`fL`, Q16.16) |
| 12 | 1 | `uint8_t` | `class_code` | Assigned class code (`hp_class_t`) |
| 13 | 1 | `uint8_t` | `reserved` | Always `0U` |
| 14 | 2 | `uint16_t` | `flags` | Output classification flag bitmask (`HP_FLAG_*`) |

### 4.3 Class Codes (`hp_class_t`, stored as `uint8_t`)

| Enumerator | Value | Description |
| :--- | ---: | :--- |
| `HP_CLASS_UNKNOWN` | `0U` | Outside defined gates / unclassifiable |
| `HP_CLASS_RBC` | `1U` | Red blood cell |
| `HP_CLASS_PLT` | `2U` | Platelet |
| `HP_CLASS_WBC` | `3U` | White blood cell |
| `HP_CLASS_DEBRIS` | `4U` | Below lower amplitude/scatter gate (debris/noise) |
| `HP_CLASS_COINCIDENCE` | `5U` | Overlapping / doublet event |
| `HP_CLASS_ARTIFACT` | `6U` | Saturated, invalid width, or timing artifact |
| `HP_CLASS_COUNT` | `7U` | Array sizing sentinel (never emitted as a record class) |

### 4.4 Output Classification Flags (`uint16_t`)

| Macro | Value | Meaning |
| :--- | :--- | :--- |
| `HP_FLAG_NONE` | `0x0000U` | Clean classification |
| `HP_FLAG_SATURATED` | `0x0001U` | Input saturation or Q16.16 arithmetic saturation occurred |
| `HP_FLAG_COINCIDENCE` | `0x0002U` | Inter-arrival coincidence or front-end coincidence hint triggered |
| `HP_FLAG_BELOW_THRESHOLD` | `0x0004U` | Signal below valid pulse threshold |
| `HP_FLAG_INVALID_WIDTH` | `0x0008U` | `width_us == 0` or exceeds valid physiological bound |
| `HP_FLAG_DIV_GUARD` | `0x0010U` | Zero/unsafe denominator guarded (`0` returned) |
| `HP_FLAG_SEQ_GAP` | `0x0020U` | `seq != (uint32_t)(prev_seq + 1U)` after first event |
| `HP_FLAG_TIME_REVERSAL` | `0x0040U` | Signed wrap-aware delta `(int32_t)(timestamp_us - prev_timestamp_us) < 0` |
| `HP_FLAG_RING_OVERFLOW` | `0x0080U` | Event ring overflow occurred since previous emitted record |
| Reserved | `0x0100U`–`0x8000U` | Must be `0U` |

### 4.5 Telemetry Frame — `hp_telemetry_frame_t` (204 bytes, 4-byte aligned)

All fields in `hp_telemetry_frame_t` are **purely algorithmic and platform-independent** so that the entire 204-byte frame, including `crc32`, matches bit-for-bit between firmware and SystemC.

| Offset | Size | Type | Field | Description |
| ---: | ---: | :--- | :--- | :--- |
| 0 | 4 | `uint32_t` | `magic` | `0x48505431U` (`"HPT1"`) |
| 4 | 2 | `uint16_t` | `version` | `0x0100U` (contract v1.0) |
| 6 | 2 | `uint16_t` | `payload_len` | `192U` (bytes at offsets `8..199`) |
| 8 | 4 | `uint32_t` | `frame_seq` | Monotonic telemetry frame counter |
| 12 | 4 | `uint32_t` | `window_start_us` | Timestamp of first event in window (`µs`; `0U` if empty) |
| 16 | 4 | `uint32_t` | `window_end_us` | Timestamp of last event in window (`µs`; `0U` if empty) |
| 20 | 28 | `uint32_t[7]` | `class_counts[HP_CLASS_COUNT]` | Per-class event counts in window |
| 48 | 4 | `uint32_t` | `raw_total` | Total classified events in window (saturates at `UINT32_MAX`) |
| 52 | 4 | `uint32_t` | `corrected_total` | Coincidence-corrected total count in window |
| 56 | 4 | `uint32_t` | `drop_count` | Cumulative dropped events |
| 60 | 4 | `uint32_t` | `overflow_count` | Saturating sum of bin overflow and ring overflow counts |
| 64 | 128 | `uint32_t[32]` | `hist_bins[HP_HIST_BINS]` | Fixed-bin amplitude/metric histogram (`HP_HIST_BINS = 32U`) |
| 192 | 4 | `int32_t` | `mean_metric_q16` | Window mean of `metric_q16` (Q16.16) |
| 196 | 4 | `int32_t` | `index_q16` | Dead-time correction factor `factor_q16` (Q16.16) |
| 200 | 4 | `uint32_t` | `crc32` | IEEE 802.3 CRC-32 over bytes `0..199` |

- **CRC-32 specification:** Reflected polynomial `0xEDB88320U`, initial value `0xFFFFFFFFU`, final XOR `0xFFFFFFFFU`.

### 4.6 Platform Health Record — `hp_health_record_t` (16 bytes, firmware-only)

Kept separate from `hp_telemetry_frame_t` so runtime stack/idle telemetry never perturbs bit-exact cross-target parity or frame CRC-32:

| Offset | Size | Type | Field | Description |
| ---: | ---: | :--- | :--- | :--- |
| 0 | 12 | `uint32_t[3]` | `stack_hwm_words[3]` | `uxTaskGetStackHighWaterMark()` for `[Pulse_ISR_Task, Classify_Task, Telemetry_Task]` |
| 12 | 4 | `uint32_t` | `idle_counter` | Incremented in `vApplicationIdleHook()` |

---

## 5. Frozen Thresholds, Statistical Definitions & Coincidence Correction

### 5.1 Pinned Gate, Histogram & Dead-Time Constants

All constants below are frozen prior to implementation and adversarial evaluation. They must be duplicated verbatim (independently, with no cross-includes) in `firmware/` and `model_systemc/`.

| Constant | Type | Exact Value | Hex | Physical / Meaning |
| :--- | :--- | ---: | :--- | :--- |
| `HP_DEAD_TIME_US` | `uint32_t` | `15U` | `0x0000000F` | Inter-arrival coincidence dead-time window (`15 µs`) |
| `HP_RT_MAX_Q16` | `int32_t` | `32768` | `0x00008000` | Maximum allowed `r·τ` occupancy (`0.50` in Q16.16) |
| `HP_WIDTH_MIN_US` | `uint16_t` | `2U` | `0x0002` | Minimum valid pulse width (`2 µs`; below = glitch) |
| `HP_WIDTH_MAX_US` | `uint16_t` | `100U` | `0x0064` | Maximum valid pulse width (`100 µs`; above = clog/bubble) |
| `HP_HIST_BINS` | `uint32_t` | `32U` | `0x00000020` | Fixed histogram bin count |
| `HP_HIST_MIN_Q16` | `int32_t` | `0` | `0x00000000` | Histogram lower bound (`0.0 fL`) |
| `HP_HIST_SHIFT` | `uint32_t` | `20U` | `0x00000014` | Right-shift for bin width `2^20 / 2^16 = 16.0 fL` |
| `HP_HIST_BIN_WIDTH_Q16` | `int32_t` | `1048576` | `0x00100000` | Exact bin width (`16.0 fL` in Q16.16) |
| `HP_HIST_MAX_Q16` | `int32_t` | `33554432` | `0x02000000` | Exclusive upper edge `32 × 16.0 = 512.0 fL` |
| `HP_DEBRIS_VOL_MAX_Q16` | `int32_t` | `131072` | `0x00020000` | Debris upper bound (`< 2.0 fL`) |
| `HP_PLT_VOL_MIN_Q16` | `int32_t` | `131072` | `0x00020000` | PLT volume lower bound (`>= 2.0 fL`) |
| `HP_PLT_VOL_MAX_Q16` | `int32_t` | `1310720` | `0x00140000` | PLT volume upper bound (`<= 20.0 fL`) |
| `HP_RBC_VOL_MIN_Q16` | `int32_t` | `2359296` | `0x00240000` | RBC volume lower bound (`>= 36.0 fL`; PLT/RBC gap `(20.0, 36.0) fL` -> `UNKNOWN`) |
| `HP_RBC_NORM_MIN_Q16` | `int32_t` | `5242880` | `0x00500000` | Reference normal MCV lower bound (`80.0 fL`, diagnostic/test reference) |
| `HP_RBC_NORM_MAX_Q16` | `int32_t` | `6553600` | `0x00640000` | Reference normal MCV upper bound (`100.0 fL`, diagnostic/test reference) |
| `HP_RBC_VOL_MAX_Q16` | `int32_t` | `10485760` | `0x00A00000` | RBC volume exclusive upper bound (`< 160.0 fL`) |
| `HP_WBC_VOL_MIN_Q16` | `int32_t` | `10485760` | `0x00A00000` | Intact WBC volume lower bound (`>= 160.0 fL`) |
| `HP_WBC_VOL_MAX_Q16` | `int32_t` | `29491200` | `0x01C20000` | WBC volume inclusive upper bound (`<= 450.0 fL`) |
| `HP_ART_VOL_MAX_Q16` | `int32_t` | `29491200` | `0x01C20000` | Upper artifact/saturation volume cutoff (`> 450.0 fL` -> `ARTIFACT`) |
| `HP_OPT_PLT_MAX_Q16` | `int32_t` | `655360` | `0x000A0000` | PLT optical/side-scatter inclusive upper bound (`<= 10.0`) |
| `HP_OPT_WBC_MIN_Q16` | `int32_t` | `1310720` | `0x00140000` | Optical WBC gate for `[36.0, 160.0) fL` overlap (`>= 20.0`) |
| `HP_OPT_MAX_Q16` | `int32_t` | `65536000` | `0x03E80000` | Optical/side-scatter saturation cutoff (`> 1000.0` -> `ARTIFACT`) |

**Dead-time math verification (`HP_DEAD_TIME_US = 15U`):**
- At peak burst `r_max = 20,000 events/s` (`0.02 events/µs`, mean spacing `50 µs`):
  `r · τ = 20,000 × 15 µs = 0.30` (`rt_q16 = 19,661`, strictly `<= HP_RT_MAX_Q16 = 32,768` with 40% headroom).
- Maximum arrival rate before clamping at `r · τ = 0.50`: `0.50 / 15 µs = 33,333.3 events/s`.
- 2nd-order series `1 + rτ + (rτ)²` vs. exact non-paralyzable `1 / (1 - rτ)`:
  - At `10,000 events/s` (`rτ = 0.15`): `1.1725` vs. `1.1765` (`-0.34%` relative error).
  - At `20,000 events/s` (`rτ = 0.30`): `1.3900` vs. `1.4286` (`-2.70%` relative error).

### 5.2 Deterministic Classification Precedence (Classify Path)

Evaluate rules in strict top-to-bottom order; the first matching class rule wins. `metric_q16` is always copied verbatim from `evt.ch_a_q16`.

1. **Sequence, timestamp & overflow flags (always executed, non-short-circuiting):**
   - If `has_prev`:
     - If `evt.seq != (uint32_t)(prev_seq + 1U)`: set `HP_FLAG_SEQ_GAP`, increment `seq_gap_count`.
     - Compute `dt_us = (uint32_t)(evt.timestamp_us - prev_timestamp_us)`.
     - If `(int32_t)dt_us < 0`: set `HP_FLAG_TIME_REVERSAL`, increment `time_reversal_count`.
   - If `ring_overflow_pending`: set `HP_FLAG_RING_OVERFLOW` and clear the pending latch.
2. **Saturation & range artifact (`HP_CLASS_ARTIFACT`):**
   - If `(evt.flags & (HP_EVT_FLAG_SAT_CH_A | HP_EVT_FLAG_SAT_CH_B)) != 0U` OR `evt.ch_a_q16 > HP_ART_VOL_MAX_Q16` OR `evt.ch_b_q16 > HP_OPT_MAX_Q16`:
     set `HP_FLAG_SATURATED`, emit `HP_CLASS_ARTIFACT`.
   - Else if `evt.ch_a_q16 < 0` OR `evt.ch_b_q16 < 0`:
     emit `HP_CLASS_ARTIFACT`.
   - Else if `evt.width_us < HP_WIDTH_MIN_US` OR `evt.width_us > HP_WIDTH_MAX_US`:
     set `HP_FLAG_INVALID_WIDTH`, emit `HP_CLASS_ARTIFACT`.
3. **Coincidence (`HP_CLASS_COINCIDENCE`):**
   - If `(evt.flags & HP_EVT_FLAG_COINC_HINT) != 0U` OR `(has_prev && !time_reversal && dt_us < HP_DEAD_TIME_US)`:
     set `HP_FLAG_COINCIDENCE`, emit `HP_CLASS_COINCIDENCE`.
4. **Debris (`HP_CLASS_DEBRIS`):**
   - If `evt.ch_a_q16 < HP_DEBRIS_VOL_MAX_Q16`:
     set `HP_FLAG_BELOW_THRESHOLD`, emit `HP_CLASS_DEBRIS`.
5. **Platelet (`HP_CLASS_PLT`):**
   - If `evt.ch_a_q16 >= HP_PLT_VOL_MIN_Q16` AND `evt.ch_a_q16 <= HP_PLT_VOL_MAX_Q16` AND `evt.ch_b_q16 <= HP_OPT_PLT_MAX_Q16`:
     emit `HP_CLASS_PLT`.
6. **White Blood Cell (`HP_CLASS_WBC`, checked before RBC for optical overlap):**
   - If `(evt.ch_a_q16 >= HP_WBC_VOL_MIN_Q16 && evt.ch_a_q16 <= HP_WBC_VOL_MAX_Q16)`
     OR `(evt.ch_a_q16 >= HP_RBC_VOL_MIN_Q16 && evt.ch_a_q16 < HP_RBC_VOL_MAX_Q16 && evt.ch_b_q16 >= HP_OPT_WBC_MIN_Q16)`:
     emit `HP_CLASS_WBC`.
7. **Red Blood Cell (`HP_CLASS_RBC`):**
   - If `evt.ch_a_q16 >= HP_RBC_VOL_MIN_Q16` AND `evt.ch_a_q16 < HP_RBC_VOL_MAX_Q16` AND `evt.ch_b_q16 < HP_OPT_WBC_MIN_Q16`:
     emit `HP_CLASS_RBC`.
8. **Fallback (`HP_CLASS_UNKNOWN`):**
   - Otherwise emit `HP_CLASS_UNKNOWN` (e.g., `(20.0, 36.0) fL` PLT/RBC ambiguity zone or small-volume pulse with optical scatter `> 10.0`).
9. **State update (unconditional after every processed event):**
   - Set `prev_seq = evt.seq`, `prev_timestamp_us = evt.timestamp_us`, `has_prev = true`.

### 5.3 Histogram, Window Mean & Dead-Time Correction

1. **Histogram (`HP_HIST_BINS = 32U`, range `[0.0, 512.0) fL`, `16.0 fL/bin`):**
   - Zero-division bin index (unsigned shift only):
     - If `metric_q16 <= HP_HIST_MIN_Q16`, `bin = 0U`.
     - Else `idx = ((uint32_t)((int64_t)metric_q16 - (int64_t)HP_HIST_MIN_Q16)) >> HP_HIST_SHIFT`; `bin = (idx >= HP_HIST_BINS) ? (HP_HIST_BINS - 1U) : idx`.
   - Population mapping reference: DEBRIS + PLT (`0–20 fL`) fall in bins `0–1`; normal RBC MCV (`80–100 fL`) falls in bins `5–6`; RBC (`36–160 fL`) spans bins `2–9`; intact WBC (`160–450 fL`) spans bins `10–28`; `>= 496 fL` clamps to bin `31`.
   - Bin counters saturate at `UINT32_MAX`; on saturation, increment `overflow_count`.
2. **Window mean (`mean_metric_q16`):**
   - Accumulate `int64_t sum_q16` and `uint32_t count` over events in the window.
   - If `count == 0U`, emit `0` (and latch `HP_FLAG_DIV_GUARD`).
   - Compute outside the classify path (in `Telemetry_Task` / telemetry phase) using round-half-away-from-zero magnitude division, clamped to `[INT32_MIN, INT32_MAX]`.
   - Avoid linking `__aeabi_ldivmod` in the classify path; telemetry scaling may bound `sum_q16` or use an explicit shift/unsigned helper.
3. **Coincidence correction (per window, telemetry path, zero `libm`):**
   - Pure integer / Q16.16 second-order non-paralyzable/Poisson dead-time approximation (no `exp()`, `log()`, or floats):
     - Let `rt_q16` be the dimensionless occupancy estimate computed with round-half-away-from-zero `(raw_total * HP_DEAD_TIME_US * HP_Q16_ONE + (window_us >> 1U)) / window_us` in Q16.16 (where `window_us = (uint32_t)(window_end_us - window_start_us)`; guard `(raw_total == 0U) || (window_us == 0U) || (window_us >= 0x80000000U)` -> `rt_q16 = 0` and latch `HP_FLAG_DIV_GUARD` where applicable), clamped to `[0, HP_RT_MAX_Q16]` (`<= 0.50`).
     - `factor_q16 = HP_Q16_ONE + rt_q16 + hp_q16_mul_sat(rt_q16, rt_q16)` (clamped to `INT32_MAX`).
     - `corrected_total = clamp_u32((raw_total * (uint64_t)factor_q16 + (1ULL << 15)) >> 16)`, lower-bounded by `raw_total`. Assign `index_q16 = factor_q16`.

---

## 6. FreeRTOS Task Architecture & Priority Hierarchy

Strict 3-task hierarchy isolating Layer 1 acquisition from Layers 2 and 3:

| Task | Priority | Role | Blocking / Sync Mechanism |
| :--- | ---: | :--- | :--- |
| `Pulse_ISR_Task` | `3` (highest) | Layer 1 — receives DMA/timer ISR trigger, validates framing/sequence, writes events into SPSC ring, tracks drops | Direct-to-task notification from ISR (`prio 0x40U`) |
| `Classify_Task` | `2` | Layer 2 — drains SPSC event ring, runs pure integer/Q16.16 classifier (no `int64_t` division), emits `hp_class_record_t`, updates histogram/stats | Direct-to-task notification from `Pulse_ISR_Task` |
| `Telemetry_Task` | `1` | Layer 3 — periodically snapshots stats, computes CRC-32 telemetry frame & health record, transmits via UART | `xTaskDelayUntil()` / notification |
| Idle | `0` (lowest) | Calls `vApplicationIdleHook()` | FreeRTOS scheduler |

**Mandatory scheduler & safety settings:**
- `configMAX_PRIORITIES = 4`
- `configUSE_PREEMPTION = 1`
- `configUSE_TIME_SLICING = 0`
- `configUSE_MUTEXES = 0` (priority inversion impossible by construction)
- `configUSE_COUNTING_SEMAPHORES = 0`
- `configCHECK_FOR_STACK_OVERFLOW = 2`
- `configUSE_IDLE_HOOK = 1`
- `INCLUDE_uxTaskGetStackHighWaterMark = 1`
- Inter-task data uses **lock-free SPSC ring buffers** (single producer, single consumer, power-of-two capacity with bitmask indexing and acquire/release memory barriers — zero mutexes).

**Required application hooks:**
- `vApplicationGetIdleTaskMemory(...)`
- `vApplicationStackOverflowHook(TaskHandle_t xTask, char *pcTaskName)`
- `app_fatal(const char *file, int line)` (target of `configASSERT`)

---

## 7. Static-Only Memory Budget

> **Note:** The values below are **design budgets** (not measured outputs). Every build must verify actual `.data` + `.bss` + stacks using `arm-none-eabi-size` against the **<= 28,672 B** internal target and **< 32,768 B** hard PS limit.

| Component | Sizing Rule | Budget (bytes) |
| :--- | :--- | ---: |
| `Pulse_ISR_Task` stack | `512` words × 4 B | 2,048 |
| `Classify_Task` stack | `512` words × 4 B | 2,048 |
| `Telemetry_Task` stack | `768` words × 4 B | 3,072 |
| Idle task stack | `configMINIMAL_STACK_SIZE` (`128` words × 4 B) | 512 |
| Task TCBs (`StaticTask_t` × 4) | ~96 B per TCB (exact checked by build) | 384 |
| Event SPSC ring (`HP_EVENT_RING_CAP = 512U`) | `512 × 20 B` (`hp_pulse_event_t`) | 10,240 |
| Classified record SPSC ring (`HP_CLASS_RING_CAP = 128U`) | `128 × 16 B` (`hp_class_record_t`) | 2,048 |
| Telemetry frame buffers (`2 × 204 B`) + health record (`16 B`) | Double-buffered output | 424 |
| Main / ISR stack (MSP, linker-reserved) | Cortex-M4 exception/ISR stack | 2,048 |
| Kernel, counters, histograms, alignment slack | Static `.data`/`.bss` | 1,024 |
| **Planned total** | | **23,848** |
| **Headroom to internal target (`28,672 B`)** | | **4,824** |
| **Headroom to hard PS limit (`32,768 B`)** | | **8,920** |

---

## 8. Throughput, Burst Depth & Zero-Drop Contract

- **Burst rate target:** Sustain bursts up to **`20,000 events/s`** (50 µs mean inter-arrival interval) with **zero dropped events** and **zero queue overflows**.
- **Event ring sizing:** `HP_EVENT_RING_CAP = 512U` (power of two; mask `0x1FFU`). At `20,000 events/s`, the ring buffers `25.6 ms` of continuous arrivals even with zero consumer drain.
- **Explicit counters (monotonic, saturating at `UINT32_MAX`):**
  - `rx_total` — events received from input source
  - `enqueued_total` — events successfully written to event ring
  - `classified_total` — events drained and classified
  - `drop_count` — events rejected due to full ring/queue
  - `ring_overflow_count` — ring overflow occurrences
  - `seq_gap_count` — detected sequence discontinuities
  - `time_reversal_count` — detected wrap-aware timestamp regressions
- **Zero-drop acceptance invariant:**
  `rx_total == enqueued_total == classified_total`, `drop_count == 0`, `ring_overflow_count == 0`.
- **Overflow policy (fail-safe):** Drop the **newest** incoming event without overwriting unread slots, increment `drop_count` and `ring_overflow_count`, and latch `HP_FLAG_RING_OVERFLOW` on the next emitted `hp_class_record_t`.

---

## 9. Host C++ / SystemC Behavioral Equivalence Rules

1. **Independent implementation:**
   - `firmware/` (bare-metal C + FreeRTOS V11.3.0) and `model_systemc/` (C++17 + SystemC 2.3.4) share **no source or header files**.
   - Both derive types, constants, arithmetic rules, record layouts, and CRC-32 solely from this document.
2. **Identical fixed-point stimulus vectors:**
   - Cross-target tests supply exact integer records (`seq`, `timestamp_us`, `ch_a_q16`, `ch_b_q16`, `width_us`, `flags`).
   - Floating-point stimulus conversion happens offline in the stimulus generator, never inside firmware or the behavioral model.
3. **Bit-for-bit parity criteria:**
   - Every emitted `hp_class_record_t` matches byte-for-byte (`seq`, `timestamp_us`, `metric_q16`, `class_code`, `reserved`, `flags`).
   - Every emitted `hp_telemetry_frame_t` matches byte-for-byte, **including `crc32`**.
   - `hp_health_record_t` (stack high-water marks and idle counter) is firmware-only and excluded from cross-target parity.
4. **Required verification gates (before committing):**
   - `bash scripts/smoke.sh` prints `SMOKE: ALL PASS`.
   - Host Unity tests pass under `-fsanitize=address,undefined`.
   - Firmware builds with `-Werror -Wdouble-promotion`, zero VFP opcodes, zero `__aeabi_f*`/`__aeabi_d*` symbols, zero `__aeabi_ldivmod` in the classify path, and RAM `<= 28,672 B` (hard fail `< 32,768 B`).
   - `cppcheck` clean on firmware/core C sources; `ruff` and `pytest` clean on Python scripts.
   - QEMU `mps2-an386` boot test passes using `-serial file:<uart_log>` with UART drain before semihosting exit (`bkpt 0xAB`).
   - Independent SystemC parity test matches firmware output bit-for-bit.
