/*
 * HemoPulse — Frozen Data & System Contract Header (C11, freestanding)
 * Contract version: 1.0.1 (docs/CONTRACT.md)
 *
 * Independent of model_systemc/: model_systemc/ MUST NOT #include this file.
 * Zero floating-point types, zero bit-fields, zero implicit padding.
 */

#ifndef HP_CONTRACT_H
#define HP_CONTRACT_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/*-----------------------------------------------------------
 * Contract version & telemetry framing metadata
 *----------------------------------------------------------*/
#define HP_CONTRACT_VERSION_MAJOR    ( 1U )
#define HP_CONTRACT_VERSION_MINOR    ( 0U )
#define HP_CONTRACT_VERSION_PATCH    ( 1U )

#define HP_TELEMETRY_MAGIC           ( 0x48505431U ) /* "HPT1" */
#define HP_TELEMETRY_VERSION         ( 0x0100U )     /* contract v1.0 */
#define HP_TELEMETRY_PAYLOAD_LEN     ( 192U )        /* offsets 8..199 */

/* IEEE 802.3 CRC-32 parameters (reflected) */
#define HP_CRC32_POLY                ( 0xEDB88320U )
#define HP_CRC32_INIT                ( 0xFFFFFFFFU )
#define HP_CRC32_XOROUT              ( 0xFFFFFFFFU )

/*-----------------------------------------------------------
 * Platform clocks & static SPSC ring capacities
 *----------------------------------------------------------*/
#define HP_SYS_TICK_HZ_ASSUMED       ( 25000000UL )
#define HP_CORE_HZ_MODEL             ( 80000000UL )

#define HP_EVENT_RING_CAP            ( 512U )
#define HP_EVENT_RING_MASK           ( HP_EVENT_RING_CAP - 1U )
#define HP_CLASS_RING_CAP            ( 128U )
#define HP_CLASS_RING_MASK           ( HP_CLASS_RING_CAP - 1U )

#define HP_RAM_TARGET_BYTES          ( 28672U )
#define HP_RAM_HARD_LIMIT_BYTES      ( 32768U )

/*-----------------------------------------------------------
 * Canonical Q16.16 fixed-point representation
 *----------------------------------------------------------*/
typedef int32_t hp_q16_t;

#define HP_Q16_SHIFT                 ( 16U )
#define HP_Q16_ONE                   ( ( hp_q16_t ) 65536 )
#define HP_Q16_HALF                  ( ( hp_q16_t ) 32768 )
#define HP_Q16_MIN                   ( ( hp_q16_t ) INT32_MIN )
#define HP_Q16_MAX                   ( ( hp_q16_t ) INT32_MAX )

/*-----------------------------------------------------------
 * Pinned gate, histogram & dead-time constants (CONTRACT.md §5.1)
 *----------------------------------------------------------*/
#define HP_DEAD_TIME_US              ( 15U )
#define HP_RT_MAX_Q16                ( ( hp_q16_t ) 32768 )     /* 0.50 */

#define HP_WIDTH_MIN_US              ( ( uint16_t ) 2U )        /* 2 us */
#define HP_WIDTH_MAX_US              ( ( uint16_t ) 100U )      /* 100 us */

#define HP_HIST_BINS                 ( 32U )
#define HP_HIST_MIN_Q16              ( ( hp_q16_t ) 0 )         /* 0.0 fL */
#define HP_HIST_SHIFT                ( 20U )                    /* 16.0 fL/bin */
#define HP_HIST_BIN_WIDTH_Q16        ( ( hp_q16_t ) 1048576 )   /* 16.0 fL */
#define HP_HIST_MAX_Q16              ( ( hp_q16_t ) 33554432 )  /* 512.0 fL */

#define HP_DEBRIS_VOL_MAX_Q16        ( ( hp_q16_t ) 131072 )    /* < 2.0 fL */
#define HP_PLT_VOL_MIN_Q16           ( ( hp_q16_t ) 131072 )    /* >= 2.0 fL */
#define HP_PLT_VOL_MAX_Q16           ( ( hp_q16_t ) 1310720 )   /* <= 20.0 fL */
#define HP_RBC_VOL_MIN_Q16           ( ( hp_q16_t ) 2359296 )   /* >= 36.0 fL */
#define HP_RBC_NORM_MIN_Q16          ( ( hp_q16_t ) 5242880 )   /* 80.0 fL ref */
#define HP_RBC_NORM_MAX_Q16          ( ( hp_q16_t ) 6553600 )   /* 100.0 fL ref */
#define HP_RBC_VOL_MAX_Q16           ( ( hp_q16_t ) 10485760 )  /* < 160.0 fL */
#define HP_WBC_VOL_MIN_Q16           ( ( hp_q16_t ) 10485760 )  /* >= 160.0 fL */
#define HP_WBC_VOL_MAX_Q16           ( ( hp_q16_t ) 29491200 )  /* <= 450.0 fL */
#define HP_ART_VOL_MAX_Q16           ( ( hp_q16_t ) 29491200 )  /* > 450.0 fL */

#define HP_OPT_PLT_MAX_Q16           ( ( hp_q16_t ) 655360 )    /* <= 10.0 */
#define HP_OPT_WBC_MIN_Q16           ( ( hp_q16_t ) 1310720 )   /* >= 20.0 */
#define HP_OPT_MAX_Q16               ( ( hp_q16_t ) 65536000 )  /* > 1000.0 */

/*-----------------------------------------------------------
 * Input event flags (hp_pulse_event_t.flags, uint16_t)
 *----------------------------------------------------------*/
#define HP_EVT_FLAG_NONE             ( ( uint16_t ) 0x0000U )
#define HP_EVT_FLAG_SAT_CH_A         ( ( uint16_t ) 0x0001U )
#define HP_EVT_FLAG_SAT_CH_B         ( ( uint16_t ) 0x0002U )
#define HP_EVT_FLAG_BASELINE_DRIFT   ( ( uint16_t ) 0x0004U )
#define HP_EVT_FLAG_COINC_HINT       ( ( uint16_t ) 0x0008U )

/*-----------------------------------------------------------
 * Output classification flags (hp_class_record_t.flags, uint16_t)
 *----------------------------------------------------------*/
#define HP_FLAG_NONE                 ( ( uint16_t ) 0x0000U )
#define HP_FLAG_SATURATED            ( ( uint16_t ) 0x0001U )
#define HP_FLAG_COINCIDENCE          ( ( uint16_t ) 0x0002U )
#define HP_FLAG_BELOW_THRESHOLD      ( ( uint16_t ) 0x0004U )
#define HP_FLAG_INVALID_WIDTH        ( ( uint16_t ) 0x0008U )
#define HP_FLAG_DIV_GUARD            ( ( uint16_t ) 0x0010U )
#define HP_FLAG_SEQ_GAP              ( ( uint16_t ) 0x0020U )
#define HP_FLAG_TIME_REVERSAL        ( ( uint16_t ) 0x0040U )
#define HP_FLAG_RING_OVERFLOW        ( ( uint16_t ) 0x0080U )

/*-----------------------------------------------------------
 * Class codes (stored as uint8_t in hp_class_record_t.class_code)
 *----------------------------------------------------------*/
typedef enum hp_class
{
    HP_CLASS_UNKNOWN     = 0U,
    HP_CLASS_RBC         = 1U,
    HP_CLASS_PLT         = 2U,
    HP_CLASS_WBC         = 3U,
    HP_CLASS_DEBRIS      = 4U,
    HP_CLASS_COINCIDENCE = 5U,
    HP_CLASS_ARTIFACT    = 6U,
    HP_CLASS_COUNT       = 7U
} hp_class_t;

/*-----------------------------------------------------------
 * Canonical little-endian records (zero implicit padding)
 *----------------------------------------------------------*/
typedef struct hp_pulse_event
{
    uint32_t seq;
    uint32_t timestamp_us;
    hp_q16_t ch_a_q16;
    hp_q16_t ch_b_q16;
    uint16_t width_us;
    uint16_t flags;
} hp_pulse_event_t;

typedef struct hp_class_record
{
    uint32_t seq;
    uint32_t timestamp_us;
    hp_q16_t metric_q16;
    uint8_t  class_code;
    uint8_t  reserved;
    uint16_t flags;
} hp_class_record_t;

typedef struct hp_telemetry_frame
{
    uint32_t magic;
    uint16_t version;
    uint16_t payload_len;
    uint32_t frame_seq;
    uint32_t window_start_us;
    uint32_t window_end_us;
    uint32_t class_counts[ HP_CLASS_COUNT ];
    uint32_t raw_total;
    uint32_t corrected_total;
    uint32_t drop_count;
    uint32_t overflow_count;
    uint32_t hist_bins[ HP_HIST_BINS ];
    hp_q16_t mean_metric_q16;
    hp_q16_t index_q16;
    uint32_t crc32;
} hp_telemetry_frame_t;

typedef struct hp_health_record
{
    uint32_t stack_hwm_words[ 3 ];
    uint32_t idle_counter;
} hp_health_record_t;

/*-----------------------------------------------------------
 * Compile-time contract assertions (sizes, alignments, offsets)
 *----------------------------------------------------------*/
_Static_assert( ( HP_EVENT_RING_CAP & HP_EVENT_RING_MASK ) == 0U,
                "HP_EVENT_RING_CAP must be a power of two" );
_Static_assert( ( HP_CLASS_RING_CAP & HP_CLASS_RING_MASK ) == 0U,
                "HP_CLASS_RING_CAP must be a power of two" );
_Static_assert( HP_RT_MAX_Q16 == HP_Q16_HALF,
                "HP_RT_MAX_Q16 must equal 0.50 in Q16.16" );
_Static_assert( HP_HIST_BIN_WIDTH_Q16 == ( ( hp_q16_t )( 1UL << HP_HIST_SHIFT ) ),
                "HP_HIST_BIN_WIDTH_Q16 must match 1 << HP_HIST_SHIFT" );
_Static_assert( ( uint32_t ) HP_HIST_MAX_Q16 ==
                    ( HP_HIST_BINS * ( uint32_t ) HP_HIST_BIN_WIDTH_Q16 ),
                "HP_HIST_MAX_Q16 must equal HP_HIST_BINS * HP_HIST_BIN_WIDTH_Q16" );
_Static_assert( HP_PLT_VOL_MAX_Q16 < HP_RBC_VOL_MIN_Q16,
                "PLT and RBC volume ranges must remain separated" );
_Static_assert( HP_RBC_VOL_MAX_Q16 == HP_WBC_VOL_MIN_Q16,
                "RBC upper bound must meet intact WBC lower bound" );
_Static_assert( HP_WBC_VOL_MAX_Q16 == HP_ART_VOL_MAX_Q16,
                "WBC upper bound must match artifact cutoff" );

/* hp_pulse_event_t: 20 bytes, 4-byte aligned */
_Static_assert( sizeof( hp_pulse_event_t ) == 20U, "hp_pulse_event_t size" );
_Static_assert( _Alignof( hp_pulse_event_t ) == 4U, "hp_pulse_event_t align" );
_Static_assert( offsetof( hp_pulse_event_t, seq ) == 0U, "pulse.seq offset" );
_Static_assert( offsetof( hp_pulse_event_t, timestamp_us ) == 4U, "pulse.timestamp_us offset" );
_Static_assert( offsetof( hp_pulse_event_t, ch_a_q16 ) == 8U, "pulse.ch_a_q16 offset" );
_Static_assert( offsetof( hp_pulse_event_t, ch_b_q16 ) == 12U, "pulse.ch_b_q16 offset" );
_Static_assert( offsetof( hp_pulse_event_t, width_us ) == 16U, "pulse.width_us offset" );
_Static_assert( offsetof( hp_pulse_event_t, flags ) == 18U, "pulse.flags offset" );

/* hp_class_record_t: 16 bytes, 4-byte aligned */
_Static_assert( sizeof( hp_class_record_t ) == 16U, "hp_class_record_t size" );
_Static_assert( _Alignof( hp_class_record_t ) == 4U, "hp_class_record_t align" );
_Static_assert( offsetof( hp_class_record_t, seq ) == 0U, "class.seq offset" );
_Static_assert( offsetof( hp_class_record_t, timestamp_us ) == 4U, "class.timestamp_us offset" );
_Static_assert( offsetof( hp_class_record_t, metric_q16 ) == 8U, "class.metric_q16 offset" );
_Static_assert( offsetof( hp_class_record_t, class_code ) == 12U, "class.class_code offset" );
_Static_assert( offsetof( hp_class_record_t, reserved ) == 13U, "class.reserved offset" );
_Static_assert( offsetof( hp_class_record_t, flags ) == 14U, "class.flags offset" );

/* hp_telemetry_frame_t: 204 bytes, 4-byte aligned */
_Static_assert( sizeof( hp_telemetry_frame_t ) == 204U, "hp_telemetry_frame_t size" );
_Static_assert( _Alignof( hp_telemetry_frame_t ) == 4U, "hp_telemetry_frame_t align" );
_Static_assert( offsetof( hp_telemetry_frame_t, magic ) == 0U, "tlm.magic offset" );
_Static_assert( offsetof( hp_telemetry_frame_t, version ) == 4U, "tlm.version offset" );
_Static_assert( offsetof( hp_telemetry_frame_t, payload_len ) == 6U, "tlm.payload_len offset" );
_Static_assert( offsetof( hp_telemetry_frame_t, frame_seq ) == 8U, "tlm.frame_seq offset" );
_Static_assert( offsetof( hp_telemetry_frame_t, window_start_us ) == 12U, "tlm.window_start_us offset" );
_Static_assert( offsetof( hp_telemetry_frame_t, window_end_us ) == 16U, "tlm.window_end_us offset" );
_Static_assert( offsetof( hp_telemetry_frame_t, class_counts ) == 20U, "tlm.class_counts offset" );
_Static_assert( offsetof( hp_telemetry_frame_t, raw_total ) == 48U, "tlm.raw_total offset" );
_Static_assert( offsetof( hp_telemetry_frame_t, corrected_total ) == 52U, "tlm.corrected_total offset" );
_Static_assert( offsetof( hp_telemetry_frame_t, drop_count ) == 56U, "tlm.drop_count offset" );
_Static_assert( offsetof( hp_telemetry_frame_t, overflow_count ) == 60U, "tlm.overflow_count offset" );
_Static_assert( offsetof( hp_telemetry_frame_t, hist_bins ) == 64U, "tlm.hist_bins offset" );
_Static_assert( offsetof( hp_telemetry_frame_t, mean_metric_q16 ) == 192U, "tlm.mean_metric_q16 offset" );
_Static_assert( offsetof( hp_telemetry_frame_t, index_q16 ) == 196U, "tlm.index_q16 offset" );
_Static_assert( offsetof( hp_telemetry_frame_t, crc32 ) == 200U, "tlm.crc32 offset" );
_Static_assert( ( offsetof( hp_telemetry_frame_t, crc32 ) -
                  offsetof( hp_telemetry_frame_t, frame_seq ) ) == HP_TELEMETRY_PAYLOAD_LEN,
                "HP_TELEMETRY_PAYLOAD_LEN mismatch" );

/* hp_health_record_t: 16 bytes, 4-byte aligned */
_Static_assert( sizeof( hp_health_record_t ) == 16U, "hp_health_record_t size" );
_Static_assert( _Alignof( hp_health_record_t ) == 4U, "hp_health_record_t align" );
_Static_assert( offsetof( hp_health_record_t, stack_hwm_words ) == 0U, "health.stack_hwm_words offset" );
_Static_assert( offsetof( hp_health_record_t, idle_counter ) == 12U, "health.idle_counter offset" );

#ifdef __cplusplus
}
#endif

#endif /* HP_CONTRACT_H */
