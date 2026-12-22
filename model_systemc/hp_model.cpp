#include "hp_model.hpp"

#include "hp_fixed_point.hpp"

namespace hp {

namespace {

inline void write_u16_le(uint8_t* dst, uint16_t val) noexcept {
    dst[0] = static_cast<uint8_t>(val & 0xFFU);
    dst[1] = static_cast<uint8_t>((val >> 8U) & 0xFFU);
}

inline void write_u32_le(uint8_t* dst, uint32_t val) noexcept {
    dst[0] = static_cast<uint8_t>(val & 0xFFU);
    dst[1] = static_cast<uint8_t>((val >> 8U) & 0xFFU);
    dst[2] = static_cast<uint8_t>((val >> 16U) & 0xFFU);
    dst[3] = static_cast<uint8_t>((val >> 24U) & 0xFFU);
}

inline void write_i32_le(uint8_t* dst, int32_t val) noexcept {
    write_u32_le(dst, static_cast<uint32_t>(val));
}

}  // namespace

uint32_t hp_crc32_ieee(const uint8_t* data, std::size_t len) noexcept {
    uint32_t crc = HP_CRC32_INIT;
    for (std::size_t i = 0U; i < len; ++i) {
        crc ^= static_cast<uint32_t>(data[i]);
        for (uint32_t bit = 0U; bit < 8U; ++bit) {
            if ((crc & 1U) != 0U) {
                crc = (crc >> 1U) ^ HP_CRC32_POLY_REFLECTED;
            } else {
                crc >>= 1U;
            }
        }
    }
    return crc ^ HP_CRC32_XOR_OUT;
}

void hp_serialize_telemetry_frame_body(const hp_telemetry_frame_t& frame,
                                       uint8_t out[HP_FRAME_CRC_OFFSET]) noexcept {
    std::size_t off = 0U;
    write_u32_le(&out[off], frame.magic);
    off += 4U;
    write_u16_le(&out[off], frame.version);
    off += 2U;
    write_u16_le(&out[off], frame.payload_len);
    off += 2U;
    write_u32_le(&out[off], frame.frame_seq);
    off += 4U;
    write_u32_le(&out[off], frame.window_start_us);
    off += 4U;
    write_u32_le(&out[off], frame.window_end_us);
    off += 4U;
    for (uint32_t i = 0U; i < HP_CLASS_COUNT; ++i) {
        write_u32_le(&out[off], frame.class_counts[i]);
        off += 4U;
    }
    write_u32_le(&out[off], frame.raw_total);
    off += 4U;
    write_u32_le(&out[off], frame.corrected_total);
    off += 4U;
    write_u32_le(&out[off], frame.drop_count);
    off += 4U;
    write_u32_le(&out[off], frame.overflow_count);
    off += 4U;
    for (uint32_t i = 0U; i < HP_HIST_BINS; ++i) {
        write_u32_le(&out[off], frame.hist_bins[i]);
        off += 4U;
    }
    write_i32_le(&out[off], frame.mean_metric_q16);
    off += 4U;
    write_i32_le(&out[off], frame.index_q16);
}

void hp_serialize_telemetry_frame(const hp_telemetry_frame_t& frame,
                                  uint8_t out[HP_FRAME_SIZE]) noexcept {
    hp_serialize_telemetry_frame_body(frame, out);
    write_u32_le(&out[HP_FRAME_CRC_OFFSET], frame.crc32);
}

DeadTimeResult hp_compute_dead_time_correction(uint32_t raw_total,
                                               uint32_t window_start_us,
                                               uint32_t window_end_us) noexcept {
    DeadTimeResult res{};
    res.rt_q16 = 0;
    res.factor_q16 = HP_Q16_ONE;
    res.corrected_total = raw_total;
    res.div_guard = false;
    res.rt_clamped = false;
    res.saturated = false;

    const uint32_t window_us = static_cast<uint32_t>(window_end_us - window_start_us);
    if ((raw_total == 0U) || (window_us == 0U) || (window_us >= 0x80000000U)) {
        res.div_guard = true;
        return res;
    }

    // raw_total * HP_DEAD_TIME_US * HP_Q16_ONE fits in uint64_t (< 2^52).
    const uint64_t num = static_cast<uint64_t>(raw_total) *
                         static_cast<uint64_t>(HP_DEAD_TIME_US) *
                         static_cast<uint64_t>(HP_Q16_ONE);
    const uint64_t rt_raw = hp_u64_div_round_u32(num, window_us, &res.div_guard);
    if (rt_raw > static_cast<uint64_t>(HP_RT_MAX_Q16)) {
        res.rt_q16 = HP_RT_MAX_Q16;
        res.rt_clamped = true;
    } else {
        res.rt_q16 = static_cast<hp_q16_t>(rt_raw);
    }

    const hp_q16_t rt_sq_q16 = hp_q16_mul_sat(res.rt_q16, res.rt_q16, &res.saturated);
    const hp_q16_t one_plus_rt = hp_q16_add_sat(HP_Q16_ONE, res.rt_q16, &res.saturated);
    res.factor_q16 = hp_q16_add_sat(one_plus_rt, rt_sq_q16, &res.saturated);

    const uint64_t corr_num =
        static_cast<uint64_t>(raw_total) * static_cast<uint64_t>(static_cast<uint32_t>(res.factor_q16));
    const uint64_t corr_u64 = (corr_num + static_cast<uint64_t>(HP_Q16_HALF)) >> 16U;

    if (corr_u64 > static_cast<uint64_t>(std::numeric_limits<uint32_t>::max())) {
        res.corrected_total = std::numeric_limits<uint32_t>::max();
        res.saturated = true;
    } else if (corr_u64 < static_cast<uint64_t>(raw_total)) {
        res.corrected_total = raw_total;
    } else {
        res.corrected_total = static_cast<uint32_t>(corr_u64);
    }

    return res;
}

HemoPulseModel::HemoPulseModel() noexcept {
    reset();
}

void HemoPulseModel::reset() noexcept {
    has_prev_ = false;
    prev_seq_ = 0U;
    prev_timestamp_us_ = 0U;
    ring_overflow_pending_ = false;

    classified_total_ = 0U;
    seq_gap_count_ = 0U;
    time_reversal_count_ = 0U;
    ring_overflow_count_ = 0U;
    div_guard_latched_ = false;

    reset_window();
}

void HemoPulseModel::reset_window() noexcept {
    window_has_events_ = false;
    window_start_us_ = 0U;
    window_end_us_ = 0U;
    for (uint32_t i = 0U; i < HP_CLASS_COUNT; ++i) {
        class_counts_[i] = 0U;
    }
    raw_total_ = 0U;
    for (uint32_t i = 0U; i < HP_HIST_BINS; ++i) {
        hist_bins_[i] = 0U;
    }
    bin_overflow_count_ = 0U;
    sum_q16_ = 0;
}

void HemoPulseModel::notify_ring_overflow() noexcept {
    ring_overflow_count_ = hp_u32_add_sat(ring_overflow_count_, 1U);
    ring_overflow_pending_ = true;
}

hp_class_record_t HemoPulseModel::classify_event(const hp_pulse_event_t& evt) noexcept {
    uint16_t flags = HP_FLAG_NONE;
    uint32_t dt_us = 0U;
    bool time_reversal = false;

    // Section 5.2 Rule 1: Sequence, timestamp, and overflow flags (non-short-circuiting).
    if (has_prev_) {
        if (evt.seq != static_cast<uint32_t>(prev_seq_ + 1U)) {
            flags |= HP_FLAG_SEQ_GAP;
            seq_gap_count_ = hp_u32_add_sat(seq_gap_count_, 1U);
        }
        dt_us = static_cast<uint32_t>(evt.timestamp_us - prev_timestamp_us_);
        time_reversal = (dt_us & 0x80000000U) != 0U;
        if (time_reversal) {
            flags |= HP_FLAG_TIME_REVERSAL;
            time_reversal_count_ = hp_u32_add_sat(time_reversal_count_, 1U);
        }
    }
    if (ring_overflow_pending_) {
        flags |= HP_FLAG_RING_OVERFLOW;
        ring_overflow_pending_ = false;
    }

    hp_class_t class_code = HP_CLASS_UNKNOWN;

    // Section 5.2 Rule 2: Saturation and range artifact.
    if (((evt.flags & (HP_EVT_FLAG_SAT_CH_A | HP_EVT_FLAG_SAT_CH_B)) != 0U) ||
        (evt.ch_a_q16 > HP_ART_VOL_MAX_Q16) ||
        (evt.ch_b_q16 > HP_OPT_MAX_Q16)) {
        flags |= HP_FLAG_SATURATED;
        class_code = HP_CLASS_ARTIFACT;
    } else if ((evt.ch_a_q16 < 0) || (evt.ch_b_q16 < 0)) {
        class_code = HP_CLASS_ARTIFACT;
    } else if ((evt.width_us < HP_WIDTH_MIN_US) || (evt.width_us > HP_WIDTH_MAX_US)) {
        flags |= HP_FLAG_INVALID_WIDTH;
        class_code = HP_CLASS_ARTIFACT;
    }
    // Section 5.2 Rule 3: Coincidence.
    else if (((evt.flags & HP_EVT_FLAG_COINC_HINT) != 0U) ||
             (has_prev_ && !time_reversal && (dt_us < HP_DEAD_TIME_US))) {
        flags |= HP_FLAG_COINCIDENCE;
        class_code = HP_CLASS_COINCIDENCE;
    }
    // Section 5.2 Rule 4: Debris.
    else if (evt.ch_a_q16 < HP_DEBRIS_VOL_MAX_Q16) {
        flags |= HP_FLAG_BELOW_THRESHOLD;
        class_code = HP_CLASS_DEBRIS;
    }
    // Section 5.2 Rule 5: Platelet.
    else if ((evt.ch_a_q16 >= HP_PLT_VOL_MIN_Q16) &&
             (evt.ch_a_q16 <= HP_PLT_VOL_MAX_Q16) &&
             (evt.ch_b_q16 <= HP_OPT_PLT_MAX_Q16)) {
        class_code = HP_CLASS_PLT;
    }
    // Section 5.2 Rule 6: White Blood Cell (checked before RBC for optical overlap).
    else if (((evt.ch_a_q16 >= HP_WBC_VOL_MIN_Q16) && (evt.ch_a_q16 <= HP_WBC_VOL_MAX_Q16)) ||
             ((evt.ch_a_q16 >= HP_RBC_VOL_MIN_Q16) &&
              (evt.ch_a_q16 < HP_RBC_VOL_MAX_Q16) &&
              (evt.ch_b_q16 >= HP_OPT_WBC_MIN_Q16))) {
        class_code = HP_CLASS_WBC;
    }
    // Section 5.2 Rule 7: Red Blood Cell.
    else if ((evt.ch_a_q16 >= HP_RBC_VOL_MIN_Q16) &&
             (evt.ch_a_q16 < HP_RBC_VOL_MAX_Q16) &&
             (evt.ch_b_q16 < HP_OPT_WBC_MIN_Q16)) {
        class_code = HP_CLASS_RBC;
    }
    // Section 5.2 Rule 8: Fallback.
    else {
        class_code = HP_CLASS_UNKNOWN;
    }

    // Section 5.2 Rule 9: Unconditional state update.
    prev_seq_ = evt.seq;
    prev_timestamp_us_ = evt.timestamp_us;
    has_prev_ = true;

    // Window statistics & histogram accumulation.
    if (!window_has_events_) {
        window_start_us_ = evt.timestamp_us;
        window_has_events_ = true;
    }
    window_end_us_ = evt.timestamp_us;

    classified_total_ = hp_u32_add_sat(classified_total_, 1U);
    raw_total_ = hp_u32_add_sat(raw_total_, 1U);
    class_counts_[static_cast<uint8_t>(class_code)] =
        hp_u32_add_sat(class_counts_[static_cast<uint8_t>(class_code)], 1U);

    const uint32_t bin = hp_hist_bin_index(evt.ch_a_q16);
    if (hist_bins_[bin] == std::numeric_limits<uint32_t>::max()) {
        bin_overflow_count_ = hp_u32_add_sat(bin_overflow_count_, 1U);
    } else {
        hist_bins_[bin] += 1U;
    }

    sum_q16_ = hp_i64_add_sat(sum_q16_, static_cast<int64_t>(evt.ch_a_q16));

    hp_class_record_t rec{};
    rec.seq = evt.seq;
    rec.timestamp_us = evt.timestamp_us;
    rec.metric_q16 = evt.ch_a_q16;
    rec.class_code = static_cast<uint8_t>(class_code);
    rec.reserved = 0U;
    rec.flags = flags;
    return rec;
}

hp_telemetry_frame_t HemoPulseModel::build_telemetry_frame(uint32_t frame_seq,
                                                           uint32_t drop_count,
                                                           uint32_t ring_overflow_count) const noexcept {
    hp_telemetry_frame_t frame{};
    frame.magic = HP_FRAME_MAGIC;
    frame.version = HP_FRAME_VERSION;
    frame.payload_len = HP_FRAME_PAYLOAD_LEN;
    frame.frame_seq = frame_seq;
    frame.window_start_us = window_has_events_ ? window_start_us_ : 0U;
    frame.window_end_us = window_has_events_ ? window_end_us_ : 0U;

    for (uint32_t i = 0U; i < HP_CLASS_COUNT; ++i) {
        frame.class_counts[i] = class_counts_[i];
    }

    frame.raw_total = raw_total_;
    frame.drop_count = drop_count;
    frame.overflow_count = hp_u32_add_sat(bin_overflow_count_, ring_overflow_count);

    for (uint32_t i = 0U; i < HP_HIST_BINS; ++i) {
        frame.hist_bins[i] = hist_bins_[i];
    }

    bool mean_sat = false;
    bool mean_div_guard = false;
    frame.mean_metric_q16 = hp_q16_mean_round_sat(sum_q16_, raw_total_, &mean_sat, &mean_div_guard);
    if (mean_div_guard) {
        div_guard_latched_ = true;
    }

    const DeadTimeResult dt =
        hp_compute_dead_time_correction(raw_total_, frame.window_start_us, frame.window_end_us);
    if (dt.div_guard) {
        div_guard_latched_ = true;
    }
    frame.corrected_total = dt.corrected_total;
    frame.index_q16 = dt.factor_q16;

    uint8_t body[HP_FRAME_CRC_OFFSET]{};
    hp_serialize_telemetry_frame_body(frame, body);
    frame.crc32 = hp_crc32_ieee(body, HP_FRAME_CRC_OFFSET);

    return frame;
}

}  // namespace hp
