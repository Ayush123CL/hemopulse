# HemoPulse Data and System Contract

**Version 1.2 — PROPOSAL. Pending team approval and validation on training-generator data.**

Scope: INNOVOLT PS 01. Supersedes all earlier contract drafts. No expected outputs or CRC values
are pinned here. `[P]` marks a PROVISIONAL value or rule that the PS does not mandate.
Numbers from the retired v1.1 reference script must not be used as expected results.

---

## A. Hard PS requirements

| ID | Requirement |
|---|---|
| A1 | Pure C bare-metal + FreeRTOS on Cortex-M4/M7 (QEMU or host mock), plus an equivalent C++/SystemC model with a documented cycle-cost model |
| A2 | Dual-channel 5 MSPS per channel, 12-bit in 16-bit; Ch1 impedance, Ch2 forward scatter |
| A3 | DMA half/full transfer, double buffering, adaptive baseline, hysteresis peak detector |
| A4 | Priorities Pulse_ISR_Task > Classify_Task > Telemetry_Task; no classifier in Layer 1 |
| A5 | Layer 1 keeps working with zero dropped pulses and no queue overflow if Layers 2/3 are delayed or stalled |
| A6 | Q16.16 fixed-point data path; no FPU, float or soft-float |
| A7 | Classification <= 15 us per pulse; state clock and measurement method |
| A8 | 10,000 events/s sustained; >= 20,000 events/s for 100 ms; zero drops, zero queue overflows |
| A9 | RAM (data + stacks + buffers) < 32,768 B; report flash |
| A10 | Height, AUC, width; decision tree or linear classifier; RBC / platelet / artifact-unknown |
| A11 | Every flagged event: class, confidence, contributing features |
| A12 | Counts, volume histograms, MCV, RDW, MPV, anomaly flags; UART frames with CRC |
| A13 | Coincidence, off-axis, overlap, cell-size, clog/bubble, drift/saturation/channel fault, dilution and compound handling per PS section 4 |

## 0. Platform, governance, arithmetic

- QEMU `mps2-an386`; `-mcpu=cortex-m4 -mthumb -mfloat-abi=soft`; FreeRTOS V11.3.0 `ARM_CM3` port.
- Static allocation only. `configPRIO_BITS=8`, kernel priority `0xFF`, max syscall `0x40` (measured on QEMU).
- `model_systemc/` includes no firmware file. Nothing is tuned on or read from `tests_adversarial/`.
- Every reported measurement comes from a script.
- `hp_q16_t` is int32 Q16.16. Features and outputs are Q16.16; event, bin and sample counts are integers.
- uint64 is used only for integer multiply, divide and accumulation. **No 64-bit division in Layer 2.**
- `rdiv(a,b) = (a + (b>>1)) / b`; if b == 0 return 0, set DIV_GUARD, clear the matching valid bit.
- All signed scaling rounds half away from zero; saturate to int32 and set SATURATED.

## 1. Input stream and run configuration

Header: magic, version, n_pairs, `gain_a_q16`, `gain_b_q16`, `ch2_offset`, `boot_w`, `boot_r_q16`
(last two from a calibration run). Body: interleaved `uint16_t ch1, uint16_t ch2`, low 12 bits.
Both implementations read the same file. `run_diff.py` on event records is a Layer-2 unit harness
only and does **not** demonstrate A1 equivalence.

- Runs are shorter than 2^32 samples (about 859 s).
- Sample index n to time without a divide: `us = (uint32_t)(((uint64_t)n * 0xCCCCCCCDu) >> 34)`.
- DMA: double buffer, 2 halves x 256 pairs [P] (51.2 us per half).

## 2. Layer 1 (Pulse_ISR_Task)

The DMA ISR (priority 0x40) only notifies the task. Layer 1 uses no Q16.16 scaling, no division
and no classifier. Filter and detector state persist across half buffers.

**Filter.** Per channel moving average of 4 [P]: `s += x[n] - x[n-4]; y = s >> 2`. Preload with the first sample.

**Baseline.** `acc` holds baseline << K, K = 10 [P]. `d = (int)y - (acc >> K)`.
Update `acc += y - (acc >> K)` only when idle and `d < T_off`. Frozen during a pulse.
Warm-up 1024 samples [P] with no detection; generator streams need a quiet preamble (C-6).

**Noise and hysteresis [P].** While idle: `nz += |d| - (nz >> K)`, `noise = nz >> K`.
`T_on = max(10, 6*noise)` (shifts and adds), `T_off = T_on >> 1`. Frozen during a pulse.

**Pulse isolation.** Ch1 anchored. Start when `d1 > T_on`; end when `d1 <= T_off`.
Ch2 is read at `n + ch2_offset` (default 0 [P], range 0..15) over the same window.
- Samples are clamped to >= 0 before every sum and maximum.
- `height_a/b` = maximum; `auc_a/b` = saturating uint32 sum; `width_samples` = samples in window.
- At width 511: close, set CLAMPED_WIDTH, re-seed the baseline to the current y.
- Widths under 5 samples [P] are discarded and counted in `glitch_count`.

**peak_count [P].** `H = max(T_on, cur_max >> 3)`. Count a peak when d1 falls H below the running
maximum; re-arm when it rises H above the running minimum. Count the last rise at pulse end.
Saturate at 255.

**Threshold trade-off.** Lower T_on finds smaller platelets but raises false counts from noise.
Measure detection recall and false pulses per second for multipliers {4, 6, 8} at each noise
level, and record the chosen point. A missed pulse here cannot be recovered later.

**Faults [P].** Per block of 2^16 samples, inspect every 16th raw sample per channel.
- Rail fault: >= 3/4 of inspected samples equal to 0 or 4095.
- Flatline fault: max == min.
- Dead Ch2: >= 32 Ch1 pulses in the block and no `height_b` above T_on of Ch2.
- FAULT_x after 2 consecutive bad blocks; sticky.
- DRIFT: |baseline - warm-up baseline| > 100 counts.
- SAT_x (pulse): raw maximum in the pulse >= 4090. Sustained rail is a fault, not SAT.

### 2.1 Event, 24 bytes, 4-byte aligned

| Off | Type | Field |
|---:|---|---|
| 0 | u32 | seq (assigned to every detected pulse, even if then dropped) |
| 4 | u32 | timestamp_us (onset) |
| 8 | u32 | auc_a |
| 12 | u32 | auc_b |
| 16 | u16 | height_a |
| 18 | u16 | height_b |
| 20 | u16 | width_samples |
| 22 | u8 | flags: 0 SAT_A, 1 SAT_B, 2 DRIFT, 3 CLAMPED_WIDTH, 4 OVF_BEFORE |
| 23 | u8 | peak_count |

OVF_BEFORE is an addition needed for a deterministic RING_OVERFLOW: after a failed enqueue the
producer sets it on the next event it enqueues.

### 2.2 Status record, 16 bytes (ring of 16)

`u32 tick_us; u32 bits (FAULT_A, FAULT_B, DRIFT, RUN_END); u16 base_a; u16 base_b; u16 noise_a; u16 noise_b;`
One per block and one at run end. `tick_us = min(block end, onset of any open pulse)`, so no later
event can be older. Classify applies all status records with `tick_us <= event.timestamp_us` before
that event. Ticks also close windows when no pulses arrive.

## 3. Layer 2 (Classify_Task)

### 3.1 Features (32-bit only)

| Feature | Formula |
|---|---|
| vol_q16 | `min((uint64_t)height_a * (uint64_t)gain_a_q16, INT32_MAX)` |
| hb_q16 | same with height_b, gain_b_q16 |
| auc_a_f, auc_b_f | `auc << 6` (unit: 1024 counts) |
| width | integer samples |
| r_w = auc_a/height_a | `((auc_a << 11) / height_a) << 5` |
| r_h = height_b/height_a | `(height_b << 16) / height_a` |
| r_a = auc_b/auc_a | `((auc_b << 11) / auc_a) << 5`, saturating before the shift |
| peak_count | integer |

A zero denominator gives 0 and DIV_GUARD. auc <= 511*4095, so `auc << 11` fits uint32.
Gain changes affect vol_q16 and heights; bead calibration is a stretch goal.

### 3.2 Pre-rules (first match)

| Rule | Condition | Result |
|---:|---|---|
| 1 | SAT_A | ARTIFACT, SATURATED |
| 2 | CLAMPED_WIDTH, or width outside 10..500 [P] | ARTIFACT, INVALID_WIDTH |
| 3 | vol < 2 fL [P] | ARTIFACT, BELOW_THRESHOLD |
| 4 | `2*width >= 3*ref_w` AND `2*(uint64_t)auc_a >= 3*(uint64_t)ref_r*height_a` [P] | COINCIDENCE |
| 5 | peak_count >= 2 [P] | OFFAXIS, M_SHAPE |

`ref_r` is an integer number of samples. SAT_B never rejects a pulse: it sets CH_B_INVALID and
uses the Ch1-only path. FAULT_B also sets CH_B_INVALID on each affected event, which tells which
tree a record's leaf index refers to. Rule 4 uses both PS features. It cannot see two cells that overlap almost
exactly, and a long M-shaped pulse may match it.

### 3.3 Classical baseline [P]

PLT: 2..20 fL. RBC: 36 <= vol < 160 fL. Otherwise UNKNOWN. Volume only.

### 3.4 Tree [P]

Depth <= 4, integer thresholds, trained offline on training-generator data, exported as a
generated header. Inputs: vol_q16, hb_q16, auc_a_f, auc_b_f, width, r_w, r_h, r_a, peak_count.
It applies to pulses that pass the pre-rules and must handle 20-36 fL (giant platelet vs RBC
fragment) using Ch1 and Ch2. A second Ch1-only tree is used when FAULT_B or CH_B_INVALID.
A leaf whose calibrated best-class probability is below 0.75 [P] returns UNKNOWN with that
probability as confidence.

### 3.5 Confidence

- Margin bin without division: for each test on the path, with `d = |lhs - rhs|` and
  `t = |rhs|`: `b = (8d >= t) + (4d >= t) + (2d >= t)`. Use the smallest b.
- `confidence = CONF_LUT[rule or leaf][b]`, built offline on a calibration split that was not used
  for training: `round(255 * (correct + 1) / (total + 2))`.
- Report: ECE (10 bins), Brier score, reliability table, confusion matrix, and Q16.16 vs float
  tree label agreement and accuracy loss. Targets are [P].

### 3.6 Classes and flags

Classes: 0 UNKNOWN, 1 RBC, 2 PLT, 3 ARTIFACT, 4 COINCIDENCE, 5 OFFAXIS. PS grouping: 0, 3, 4, 5
are artifact/unknown.

Flags (bit): 0 SATURATED, 1 COINCIDENCE, 2 BELOW_THRESHOLD, 3 INVALID_WIDTH, 4 DIV_GUARD,
5 SEQ_GAP, 6 TIME_REVERSAL, 7 RING_OVERFLOW, 8 M_SHAPE, 9 LARGE (vol >= 160 fL), 10 CH_B_INVALID.

- SEQ_GAP: not the first event and `seq != (uint32_t)(prev_seq + 1u)`.
- TIME_REVERSAL: not the first event and `((uint32_t)(ts - prev_ts) & 0x80000000u) != 0`. Never advances a window.
- RING_OVERFLOW: the event has OVF_BEFORE.
- DIV_GUARD: per 3.1.

### 3.7 Flagged class record, 16 bytes

Emitted when class is not RBC/PLT or flags != 0. Four uint32 words, packed with explicit shifts
(no C bit-fields):

| Word | Bits (low first) |
|---|---|
| w0 | height_a:12, height_b:12, confidence:8 |
| w1 | auc_a:21, flags:11 |
| w2 | auc_b:21, width:9, min(peak_count,3):2 |
| w3 | seq:25, class:3, rule_or_leaf:4 |

These are all the raw inputs, so every feature can be recomputed from the record and run
configuration. A depth-4 tree has at most 16 leaves; w3 rule_or_leaf is the rule id (1..5) when
class is from a pre-rule (ARTIFACT, COINCIDENCE, OFFAXIS), else the leaf index.

## 4. Windows, statistics, correction

- Window k = `[k*100000, (k+1)*100000)` us [P]. An event or status tick at or past the boundary
  closes all earlier windows (empty ones too). RUN_END closes the last. No RTOS timer.
- Statistics are cumulative.

### 4.1 Reference medians

Valid single-peak pulse: passes rules 1-3 and peak_count == 1, **including wide ones**.
Per window, uint16 histograms of width and of `r_w >> 16`: 128 bins of 4 samples, plus 16 coarse
groups of 8 bins so the median scan is at most 24 steps. Median = `4*b + 2` for the first bin
with `2*cum >= total`.
- Window 0 uses boot_w and boot_r from calibration.
- A window with >= 32 such pulses [P] sets ref_w and ref_r for the next; else keep the previous.

### 4.2 Volume accumulators

Histograms: RBC 32 bins of 4 fL from 32 fL; PLT 32 bins of 1 fL from 0.
```c
rbc_bin = ((uint32_t)vol <= (32u<<16)) ? 0u : min(31u, ((uint32_t)vol - (32u<<16)) >> 18);
plt_bin = min(31u, (uint32_t)vol >> 16);
```
Internally `vol_q4 = ((uint32_t)vol + 2048u) >> 12` keeps `n * sumsq` within uint64.
**Error budget:** rounding error <= 1/32 fL per cell (about 0.035% of a 90 fL MCV). It is internal
and never output in Q4.

- MCV_q16 = rdiv(sum_rbc << 12, n_rbc); MPV_q16 = rdiv(sum_plt << 12, n_plt)
- RDW-CV (percent, Q16.16) = rdiv(isqrt64(D) * 6553600, sum_rbc), with
  `D = (uint64_t)n*sumsq - (uint64_t)sum*sum`. Needs n_rbc >= 2, else 0 and invalid.
- **RUN_LIMIT** applies only to volume accumulators: at 2^20 cells of a population, stop adding to
  its n, sum and sumsq. Class counts and histograms continue with uint32 saturation.

### 4.3 Count assignment and coincidence correction

COINCIDENCE and OFFAXIS pulses are assigned by their own size: vol >= 28 fL [P] to RBC, else PLT.
Never by the global ratio. ARTIFACT is excluded. UNKNOWN is counted in occupancy only.

```c
m      = all pulses except ARTIFACT;
tau_q4 = 16u * ref_w;
x_q16  = rdiv((uint64_t)m * (uint64_t)tau_q4 * 65536u, (uint64_t)elapsed_us * 80u);
corr_rbc = (uint32_t)(((uint64_t)pop_rbc * factor_q16 + 32768u) >> 16);  /* same for plt */
```
LUT [P], paralyzable Poisson model: `L[k] = round(65536 * exp(u))` where `u*exp(-u) = k/64`,
k = 0..16. Generated by a host script into integer headers, one for each implementation.
Linear interpolation: `i = x>>10; f = x & 1023; L[i] + (((L[i+1]-L[i])*f + 512) >> 10)`.
x >= 16384 clamps to L[16]. Validate the model, and whether detected doublets should count
twice, against generator ground truth.

## 5. Run flags, faults, frames

| Bit | Flag | Rule | Reported trigger metrics |
|---:|---|---|---|
| 0 | HIGH_CONC | factor_q16 >= 72818 (about 10% loss) [P] or x clamped | factor, x |
| 1 | CLOG_WARNING | window median width: `4*med >= 5*boot_w` [P] | med_w, boot_w |
| 2 | CLOG_BUBBLE | complete window k>=1: warning and `4*n_k <= 3*n0`, or `4*n_k < n0` [P] | n0, n_window |
| 3 | DRIFT | status or event | |
| 4, 5 | FAULT_A, FAULT_B | section 2 | |
| 6, 7 | MICRO, MACRO | MCV < 80 / > 100 fL [P] | mcv |
| 8 | ANISO | RDW-CV > 14.5% [P] | rdw |
| 9 | REPORT_QUEUE_OVERFLOW | report ring full | counter |
| 10 | RUN_LIMIT | 4.2 | |
| 11, 12 | SAT_A, SAT_B | any | |
| 13 | DIV_GUARD | any run-level zero denominator | valid_mask |
| 31 | RUN_FINAL | | |

No per-flag confidence. A run that starts clogged has a poor n0 reference.

valid_mask bits: 0 RBC count, 1 PLT count, 2 RBC hist, 3 PLT hist, 4 MCV, 5 RDW, 6 MPV.
Invalid fields are sent as 0.
- **FAULT_A:** all bits clear.
- **FAULT_B:** RBC count, RBC hist, MCV, RDW stay (degraded, flag active); 20-36 fL becomes UNKNOWN
  with low confidence; PLT count, PLT hist, MPV are cleared because Ch2 is required to confirm
  platelets [P].

### 5.1 Telemetry frame, 356 bytes, little-endian

| Off | Type | Field |
|---:|---|---|
| 0 | u32 | magic 0x48505431 |
| 4, 6 | u16, u16 | version 0x0120; payload_len 344 |
| 8, 12, 16 | u32 | frame_seq; elapsed_us; run_flags |
| 20 | u32[6] | class_counts |
| 44, 48 | u32 | corr_rbc, corr_plt |
| 52, 56 | u32 | factor_q16, x_q16 |
| 60, 64, 68 | i32 | mcv_q16, mpv_q16, rdw_cv_q16 |
| 72, 76, 80 | u32 | valid_mask, drop_count, report_overflow_count |
| 84, 88 | u32 | n_window (valid single-peak), n0 |
| 92, 94 | u16 | med_w, boot_w |
| 96, 224 | u32[32] | rbc_hist, plt_hist |
| 352 | u32 | CRC-32 IEEE (reflected 0xEDB88320, init and xorout all ones) over 0..351 |

Flagged records go out in batches: `u32 magic; u16 count; u16 reserved; count x 16 B (count <= 16); u32 crc32`.
The required UART drain rate is about 16.75 B per flagged event at full batches.

## 6. Queues, snapshots, memory

- All inter-task queues are SPSC with acquire/release; no mutex; producers never block.
- Classify copies statistics into one of two snapshot buffers and publishes with release;
  Telemetry reads with acquire. If both are busy, skip that frame; totals are cumulative.
- Event ring 512: Classify may stall 25.6 ms at 20,000 events/s before overflow.

### 6.1 Report ring: 448 records

On full: drop the new record, raise REPORT_QUEUE_OVERFLOW and count it. Cumulative statistics
and flags are unaffected. **This is a physical SRAM bound, and it is not claimed as compliant with
A11/A8 (see C-2).**

Arithmetic bound (ring empty at stall start, Telemetry fully stalled; 20,000/s for 100 ms then
10,000/s). **Not yet proven by test.**

| Flagged fraction | Longest stall with zero report overflow |
|---:|---:|
| 5% | 796 ms |
| 10% | 348 ms |
| 22.4% | 100 ms |
| 50% | 44.8 ms |
| 100% | 22.4 ms |

### 6.2 RAM estimate (design figures; verify with arm-none-eabi-size and the map)

| Item | Bytes |
|---|---:|
| Event ring 512 x 24 | 12,288 |
| Report ring 448 x 16 | 7,168 |
| DMA double buffer 2 x 256 pairs x 4 | 2,048 |
| Stacks: Pulse 256 w, Classify 384 w, Telemetry 512 w, Idle 128 w | 5,120 |
| MSP stack | 1,024 |
| TCBs | 400 |
| Live statistics + 2 snapshots | 1,104 |
| Median histograms (2 x (128+16) x u16) | 576 |
| Frame buffers 2 x 356 | 712 |
| TX batch buffer + health record | 284 |
| Status ring + Layer 1 state | 384 |
| Other .data/.bss | 1,024 |
| **Total** | **32,132** |
| Margin under 32,768 | 636 |

The margin is thin. The maximum ring by this arithmetic is 487 records; 448 keeps a reserve.
This exceeds the previous team target of 28,672 B. With 256 records the total is 29,060 B.
Team must choose, then update AGENTS.md. Stack sizes need high-water-mark proof.

## 7. Timing

- **Model clock 80 MHz.** Layer 2 budget: 1,200 cycles/pulse, measured from dequeue through
  features, classify, statistics and report enqueue. Include the worst case: a pulse that also
  closes a window (median scan, snapshot copy, histogram clear).
- **Layer 1 budget:** one half buffer (256 pairs) is 4,096 cycles, or **16 cycles per pair**,
  including preemption by ISRs.
- **Cycle table [P]** (Cortex-M4, zero wait states, to be checked against the TRM): ALU/shift 1;
  MUL, MLA, UMULL 1; UDIV 12 (worst); LDR/STR 2; LDM/STM 1+N; branch not taken 1, taken 4;
  BL 4; exception entry 12. The model counts instructions per path, cross-checked with objdump.
  The same table is only an assumption for M7. QEMU is not cycle accurate.

### 7.1 Feasibility risk (highest priority to resolve)

Total load must satisfy `5e6*c_L1 + 20000*c_L2 + telemetry < 80e6`.
At c_L2 = 1,200 and 90% load, c_L1 must be <= **9.6 cycles per pair**. A dual-channel filter,
baseline and hysteresis loop in C is likely to cost more than that. Measure a Layer 1 prototype
before building anything else. Options if it fails: DSP SIMD on packed pairs; a coarse idle
search with full-rate reprocessing around crossings (changes results, so both implementations
must adopt it); or a higher stated clock (allowed to be stated, C-4).

## 8. Equivalence

Same sample file into firmware and model. Compare byte for byte: events, status records, class
records, frames. Health data is excluded. Compare on unstalled runs; under stall tests compare
only the items both emitted. Test vectors and expected outputs are written only after approval.

---

## B. Provisional parameters awaiting training-generator confirmation

Every `[P]` above: filter length, K, warm-up, DMA half size, noise multipliers, minimum and
maximum width, peak hysteresis, Ch2 offset, fault and drift limits, volume gates, assignment
split (28 fL), coincidence factor 1.5 and AND logic, median minimum (32), tree depth, unknown
cutoff, confidence targets, window length, LUT model, dilution limit, clog ratios, MICRO/MACRO/
ANISO limits, PLT dependence on Ch2, cycle table, ring and stack sizes.

## C. Open organizer clarifications

| ID | Question |
|---|---|
| C-1 | Are uint64 integer intermediates and accumulators acceptable under "32-bit Q16.16 only"? |
| C-2 | A telemetry stall of unbounded length must overflow any finite report ring. Is a counted report overflow, with lossless cumulative statistics, acceptable? |
| C-3 | Must run-level flags carry their own confidence? |
| C-4 | May the stated core clock differ from 80 MHz? |
| C-5 | Is external stimulus memory in QEMU excluded from the 32 KB? |
| C-6 | Is a quiet warm-up preamble allowed in the judges' streams? If not, warm-up loses pulses. |
