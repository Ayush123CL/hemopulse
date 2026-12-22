/*
 * HemoPulse — Deterministic Q16.16 Classifier & Telemetry Builder
 * Contract version: 1.0.1 (docs/CONTRACT.md §5.1–§5.3)
 *
 * Strict invariants:
 *   - Zero float / double / libm
 *   - Zero int64_t / uint64_t division (avoids __aeabi_ldivmod / __aeabi_uldivmod)
 *   - Static caller-owned state only (zero dynamic allocation)
 */

#ifndef HP_CLASSIFY_H
#define HP_CLASSIFY_H

#include <stdint.h>

#include "hp_contract.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct hp_classify_state
{
    uint32_t prev_seq;
    uint32_t prev_timestamp_us;
    uint8_t  has_prev;

    uint32_t window_start_us;
    uint32_t window_end_us;
    uint8_t  has_window;

    uint32_t window_count;
    int64_t  sum_metric_q16;

    uint32_t class_counts[ HP_CLASS_COUNT ];
    uint32_t hist_bins[ HP_HIST_BINS ];

    uint32_t classified_total;
    uint32_t seq_gap_count;
    uint32_t time_reversal_count;
    uint32_t overflow_count;
} hp_classify_state_t;

/* Initialize all classifier state and counters to zero. */
void hp_classify_init( hp_classify_state_t *st );

/* Reset per-window counts, histogram, and sum while preserving seq/time continuity. */
void hp_classify_reset_window( hp_classify_state_t *st );

/*
 * Classify a single fixed-point pulse event per CONTRACT.md §5.2 precedence.
 * Updates window histogram, class counts, sum_metric_q16, and continuity state.
 * Never performs 64-bit division.
 */
void hp_classify_event( hp_classify_state_t *st,
                        const hp_pulse_event_t *evt,
                        uint8_t ring_overflow_pending,
                        hp_class_record_t *out );

/*
 * Populate a platform-independent 204-byte hp_telemetry_frame_t with CRC-32.
 * Uses pure Q16.16 second-order dead-time correction (r*tau <= 0.50),
 * round-half-away-from-zero window mean, and index_q16 = dead-time factor_q16.
 * Excludes firmware-only hp_health_record_t.
 */
void hp_classify_build_telemetry( const hp_classify_state_t *st,
                                  uint32_t frame_seq,
                                  uint32_t drop_count,
                                  uint32_t ring_overflow_count,
                                  hp_telemetry_frame_t *out );

#ifdef __cplusplus
}
#endif

#endif /* HP_CLASSIFY_H */
