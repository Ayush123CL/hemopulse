#ifndef HP_MODEL_HPP
#define HP_MODEL_HPP

#include <cstddef>
#include <cstdint>

#include "hp_contract_types.hpp"

namespace hp {

// Section 4.5: IEEE 802.3 CRC-32 (reflected polynomial 0xEDB88320U, init/xor 0xFFFFFFFFU).
uint32_t hp_crc32_ieee(const uint8_t* data, std::size_t len) noexcept;

// Explicit little-endian serialization (does not rely on raw struct layout).
void hp_serialize_telemetry_frame_body(const hp_telemetry_frame_t& frame,
                                       uint8_t out[HP_FRAME_CRC_OFFSET]) noexcept;
void hp_serialize_telemetry_frame(const hp_telemetry_frame_t& frame,
                                  uint8_t out[HP_FRAME_SIZE]) noexcept;

// Section 5.3.3: Second-order non-paralyzable dead-time correction helper.
struct DeadTimeResult {
    hp_q16_t rt_q16;
    hp_q16_t factor_q16;
    uint32_t corrected_total;
    bool div_guard;
    bool rt_clamped;
    bool saturated;
};

DeadTimeResult hp_compute_dead_time_correction(uint32_t raw_total,
                                               uint32_t window_start_us,
                                               uint32_t window_end_us) noexcept;

// Independent behavioral model implementing docs/CONTRACT.md v1.0.2.
class HemoPulseModel {
public:
    HemoPulseModel() noexcept;

    void reset() noexcept;
    void reset_window() noexcept;

    // Signals a ring overflow event to be latched on the next emitted record.
    void notify_ring_overflow() noexcept;

    // Classifies one pulse event and updates sequence, timing, histogram, and window stats.
    hp_class_record_t classify_event(const hp_pulse_event_t& evt) noexcept;

    // Builds the 204-byte telemetry frame (including CRC-32 over serialized bytes 0..199).
    hp_telemetry_frame_t build_telemetry_frame(uint32_t frame_seq,
                                               uint32_t drop_count,
                                               uint32_t ring_overflow_count) const noexcept;

    // Diagnostic counters & latches (not part of hp_telemetry_frame_t).
    uint32_t classified_total() const noexcept { return classified_total_; }
    uint32_t seq_gap_count() const noexcept { return seq_gap_count_; }
    uint32_t time_reversal_count() const noexcept { return time_reversal_count_; }
    uint32_t bin_overflow_count() const noexcept { return bin_overflow_count_; }
    uint32_t ring_overflow_count() const noexcept { return ring_overflow_count_; }
    bool div_guard_latched() const noexcept { return div_guard_latched_; }

private:
    bool has_prev_;
    uint32_t prev_seq_;
    uint32_t prev_timestamp_us_;
    bool ring_overflow_pending_;

    uint32_t classified_total_;
    uint32_t seq_gap_count_;
    uint32_t time_reversal_count_;
    uint32_t ring_overflow_count_;
    mutable bool div_guard_latched_;

    bool window_has_events_;
    uint32_t window_start_us_;
    uint32_t window_end_us_;
    uint32_t class_counts_[HP_CLASS_COUNT];
    uint32_t raw_total_;
    uint32_t hist_bins_[HP_HIST_BINS];
    uint32_t bin_overflow_count_;
    int64_t sum_q16_;
};

}  // namespace hp

#endif  // HP_MODEL_HPP
