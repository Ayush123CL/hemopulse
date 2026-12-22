# HemoPulse Smoke-Burst Input Vectors

Input-only sequence of 7 `hp_pulse_event_t` records (contract v1.0.1).
No expected outputs are included in this file.

## Field Encoding
- `seq`: `uint32_t`, monotonic sequence number
- `timestamp_us`: `uint32_t`, event timestamp in microseconds (us)
- `ch_a_q16`: `int32_t`, calibrated cell volume in femtoliters (fL), signed Q16.16 (`raw = value_fL * 65536`)
- `ch_b_q16`: `int32_t`, normalized optical/side-scatter (dimensionless), signed Q16.16 (`raw = value * 65536`)
- `width_us`: `uint16_t`, pulse width in microseconds (us)
- `flags`: `uint16_t`, event input flag bitmask (`0x0000` = none)

## Events (in submission order)

| `seq` | `timestamp_us` (us) | `ch_a_q16` (dec) | `ch_a_q16` (hex) | `ch_b_q16` (dec) | `ch_b_q16` (hex) | `width_us` (us) | `flags` |
| --- | --- | --- | --- | --- | --- | --- | --- |
| 0 | 100 | 65536 | 0x00010000 | 65536 | 0x00010000 | 6 | 0x0000 |
| 1 | 200 | 655360 | 0x000A0000 | 196608 | 0x00030000 | 8 | 0x0000 |
| 2 | 300 | 5898240 | 0x005A0000 | 327680 | 0x00050000 | 12 | 0x0000 |
| 3 | 400 | 7208960 | 0x006E0000 | 1638400 | 0x00190000 | 14 | 0x0000 |
| 4 | 500 | 14417920 | 0x00DC0000 | 983040 | 0x000F0000 | 20 | 0x0000 |
| 5 | 510 | 5898240 | 0x005A0000 | 327680 | 0x00050000 | 12 | 0x0000 |
| 6 | 700 | 32768000 | 0x01F40000 | 327680 | 0x00050000 | 12 | 0x0000 |

## Frame Context Inputs
- `frame_seq`: `0` (`uint32_t`)
- `drop_count`: `0` (`uint32_t`)
- `ring_overflow_count`: `0` (`uint32_t`)
