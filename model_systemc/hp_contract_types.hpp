#ifndef HP_CONTRACT_TYPES_HPP
#define HP_CONTRACT_TYPES_HPP

#include <cstddef>
#include <cstdint>

static_assert(__BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__, "little-endian only");

namespace hp {

// Section 3.1: Canonical Q16.16 fixed-point representation.
using hp_q16_t = int32_t;

inline constexpr hp_q16_t HP_Q16_ONE = 65536;
inline constexpr hp_q16_t HP_Q16_HALF = 32768;
inline constexpr hp_q16_t HP_Q16_MIN = INT32_MIN;
inline constexpr hp_q16_t HP_Q16_MAX = INT32_MAX;

// Section 4.1: Input event flag bitmask (uint16_t).
inline constexpr uint16_t HP_EVT_FLAG_NONE = 0x0000U;
inline constexpr uint16_t HP_EVT_FLAG_SAT_CH_A = 0x0001U;
inline constexpr uint16_t HP_EVT_FLAG_SAT_CH_B = 0x0002U;
inline constexpr uint16_t HP_EVT_FLAG_BASELINE_DRIFT = 0x0004U;
inline constexpr uint16_t HP_EVT_FLAG_COINC_HINT = 0x0008U;

// Section 4.3: Class codes (stored as uint8_t).
enum hp_class_t : uint8_t {
    HP_CLASS_UNKNOWN = 0U,
    HP_CLASS_RBC = 1U,
    HP_CLASS_PLT = 2U,
    HP_CLASS_WBC = 3U,
    HP_CLASS_DEBRIS = 4U,
    HP_CLASS_COINCIDENCE = 5U,
    HP_CLASS_ARTIFACT = 6U,
    HP_CLASS_COUNT = 7U
};

// Section 4.4: Output classification flag bitmask (uint16_t).
inline constexpr uint16_t HP_FLAG_NONE = 0x0000U;
inline constexpr uint16_t HP_FLAG_SATURATED = 0x0001U;
inline constexpr uint16_t HP_FLAG_COINCIDENCE = 0x0002U;
inline constexpr uint16_t HP_FLAG_BELOW_THRESHOLD = 0x0004U;
inline constexpr uint16_t HP_FLAG_INVALID_WIDTH = 0x0008U;
inline constexpr uint16_t HP_FLAG_DIV_GUARD = 0x0010U;
inline constexpr uint16_t HP_FLAG_SEQ_GAP = 0x0020U;
inline constexpr uint16_t HP_FLAG_TIME_REVERSAL = 0x0040U;
inline constexpr uint16_t HP_FLAG_RING_OVERFLOW = 0x0080U;

// Section 4.5: Telemetry frame header constants and CRC-32 parameters.
inline constexpr uint32_t HP_FRAME_MAGIC = 0x48505431U;
inline constexpr uint16_t HP_FRAME_VERSION = 0x0100U;
inline constexpr uint16_t HP_FRAME_PAYLOAD_LEN = 192U;
inline constexpr std::size_t HP_FRAME_CRC_OFFSET = 200U;
inline constexpr std::size_t HP_FRAME_SIZE = 204U;
inline constexpr uint32_t HP_CRC32_POLY_REFLECTED = 0xEDB88320U;
inline constexpr uint32_t HP_CRC32_INIT = 0xFFFFFFFFU;
inline constexpr uint32_t HP_CRC32_XOR_OUT = 0xFFFFFFFFU;

// Section 5.1: Frozen gate, histogram, and dead-time constants.
inline constexpr uint32_t HP_DEAD_TIME_US = 15U;
inline constexpr hp_q16_t HP_RT_MAX_Q16 = 32768;
inline constexpr uint16_t HP_WIDTH_MIN_US = 2U;
inline constexpr uint16_t HP_WIDTH_MAX_US = 100U;

inline constexpr uint32_t HP_HIST_BINS = 32U;
inline constexpr hp_q16_t HP_HIST_MIN_Q16 = 0;
inline constexpr uint32_t HP_HIST_SHIFT = 20U;
inline constexpr hp_q16_t HP_HIST_BIN_WIDTH_Q16 = 1048576;
inline constexpr hp_q16_t HP_HIST_MAX_Q16 = 33554432;

inline constexpr hp_q16_t HP_DEBRIS_VOL_MAX_Q16 = 131072;
inline constexpr hp_q16_t HP_PLT_VOL_MIN_Q16 = 131072;
inline constexpr hp_q16_t HP_PLT_VOL_MAX_Q16 = 1310720;
inline constexpr hp_q16_t HP_RBC_VOL_MIN_Q16 = 2359296;
inline constexpr hp_q16_t HP_RBC_NORM_MIN_Q16 = 5242880;
inline constexpr hp_q16_t HP_RBC_NORM_MAX_Q16 = 6553600;
inline constexpr hp_q16_t HP_RBC_VOL_MAX_Q16 = 10485760;
inline constexpr hp_q16_t HP_WBC_VOL_MIN_Q16 = 10485760;
inline constexpr hp_q16_t HP_WBC_VOL_MAX_Q16 = 29491200;
inline constexpr hp_q16_t HP_ART_VOL_MAX_Q16 = 29491200;

inline constexpr hp_q16_t HP_OPT_PLT_MAX_Q16 = 655360;
inline constexpr hp_q16_t HP_OPT_WBC_MIN_Q16 = 1310720;
inline constexpr hp_q16_t HP_OPT_MAX_Q16 = 65536000;

// Section 4.1: Raw Pulse Event (20 bytes, 4-byte aligned).
struct hp_pulse_event_t {
    uint32_t seq;
    uint32_t timestamp_us;
    hp_q16_t ch_a_q16;
    hp_q16_t ch_b_q16;
    uint16_t width_us;
    uint16_t flags;
};

static_assert(sizeof(hp_pulse_event_t) == 20U, "hp_pulse_event_t size mismatch");
static_assert(alignof(hp_pulse_event_t) == 4U, "hp_pulse_event_t align mismatch");
static_assert(offsetof(hp_pulse_event_t, seq) == 0U, "seq offset mismatch");
static_assert(offsetof(hp_pulse_event_t, timestamp_us) == 4U, "timestamp_us offset mismatch");
static_assert(offsetof(hp_pulse_event_t, ch_a_q16) == 8U, "ch_a_q16 offset mismatch");
static_assert(offsetof(hp_pulse_event_t, ch_b_q16) == 12U, "ch_b_q16 offset mismatch");
static_assert(offsetof(hp_pulse_event_t, width_us) == 16U, "width_us offset mismatch");
static_assert(offsetof(hp_pulse_event_t, flags) == 18U, "flags offset mismatch");

// Section 4.2: Classified Event Record (16 bytes, 4-byte aligned).
struct hp_class_record_t {
    uint32_t seq;
    uint32_t timestamp_us;
    hp_q16_t metric_q16;
    uint8_t class_code;
    uint8_t reserved;
    uint16_t flags;
};

static_assert(sizeof(hp_class_record_t) == 16U, "hp_class_record_t size mismatch");
static_assert(alignof(hp_class_record_t) == 4U, "hp_class_record_t align mismatch");
static_assert(offsetof(hp_class_record_t, seq) == 0U, "seq offset mismatch");
static_assert(offsetof(hp_class_record_t, timestamp_us) == 4U, "timestamp_us offset mismatch");
static_assert(offsetof(hp_class_record_t, metric_q16) == 8U, "metric_q16 offset mismatch");
static_assert(offsetof(hp_class_record_t, class_code) == 12U, "class_code offset mismatch");
static_assert(offsetof(hp_class_record_t, reserved) == 13U, "reserved offset mismatch");
static_assert(offsetof(hp_class_record_t, flags) == 14U, "flags offset mismatch");

// Section 4.5: Telemetry Frame (204 bytes, 4-byte aligned).
struct hp_telemetry_frame_t {
    uint32_t magic;
    uint16_t version;
    uint16_t payload_len;
    uint32_t frame_seq;
    uint32_t window_start_us;
    uint32_t window_end_us;
    uint32_t class_counts[HP_CLASS_COUNT];
    uint32_t raw_total;
    uint32_t corrected_total;
    uint32_t drop_count;
    uint32_t overflow_count;
    uint32_t hist_bins[HP_HIST_BINS];
    hp_q16_t mean_metric_q16;
    hp_q16_t index_q16;
    uint32_t crc32;
};

static_assert(sizeof(hp_telemetry_frame_t) == 204U, "hp_telemetry_frame_t size mismatch");
static_assert(alignof(hp_telemetry_frame_t) == 4U, "hp_telemetry_frame_t align mismatch");
static_assert(offsetof(hp_telemetry_frame_t, magic) == 0U, "magic offset mismatch");
static_assert(offsetof(hp_telemetry_frame_t, version) == 4U, "version offset mismatch");
static_assert(offsetof(hp_telemetry_frame_t, payload_len) == 6U, "payload_len offset mismatch");
static_assert(offsetof(hp_telemetry_frame_t, frame_seq) == 8U, "frame_seq offset mismatch");
static_assert(offsetof(hp_telemetry_frame_t, window_start_us) == 12U, "window_start_us offset mismatch");
static_assert(offsetof(hp_telemetry_frame_t, window_end_us) == 16U, "window_end_us offset mismatch");
static_assert(offsetof(hp_telemetry_frame_t, class_counts) == 20U, "class_counts offset mismatch");
static_assert(offsetof(hp_telemetry_frame_t, raw_total) == 48U, "raw_total offset mismatch");
static_assert(offsetof(hp_telemetry_frame_t, corrected_total) == 52U, "corrected_total offset mismatch");
static_assert(offsetof(hp_telemetry_frame_t, drop_count) == 56U, "drop_count offset mismatch");
static_assert(offsetof(hp_telemetry_frame_t, overflow_count) == 60U, "overflow_count offset mismatch");
static_assert(offsetof(hp_telemetry_frame_t, hist_bins) == 64U, "hist_bins offset mismatch");
static_assert(offsetof(hp_telemetry_frame_t, mean_metric_q16) == 192U, "mean_metric_q16 offset mismatch");
static_assert(offsetof(hp_telemetry_frame_t, index_q16) == 196U, "index_q16 offset mismatch");
static_assert(offsetof(hp_telemetry_frame_t, crc32) == 200U, "crc32 offset mismatch");

}  // namespace hp

#endif  // HP_CONTRACT_TYPES_HPP
