/*
 * HemoPulse — Deterministic Q16.16 Classifier Implementation
 * Contract version: 1.0.1 (docs/CONTRACT.md §5.1–§5.3)
 */

#include "hp_classify.h"

#include "hp_crc32.h"
#include "hp_q16.h"

static uint32_t hp_sat_inc_u32( uint32_t v )
{
    return ( v < UINT32_MAX ) ? ( v + 1U ) : UINT32_MAX;
}

static uint32_t hp_sat_add_u32( uint32_t a, uint32_t b )
{
    const uint32_t max_add = UINT32_MAX - a;
    return ( b > max_add ) ? UINT32_MAX : ( a + b );
}

/*
 * Unsigned 64-by-32 bit division (binary restoring algorithm).
 * Avoids pulling __aeabi_ldivmod / __aeabi_uldivmod from libgcc.
 * Caller guarantees den != 0U.
 */
static uint64_t hp_udiv64_u32( uint64_t num, uint32_t den )
{
    if( num <= ( uint64_t ) UINT32_MAX )
    {
        return ( uint64_t )( ( uint32_t ) num / den );
    }

    uint64_t q = 0ULL;
    uint64_t r = 0ULL;

    for( int i = 63; i >= 0; i-- )
    {
        r = ( r << 1U ) | ( ( num >> ( uint32_t ) i ) & 1ULL );
        if( r >= ( uint64_t ) den )
        {
            r -= ( uint64_t ) den;
            q |= ( 1ULL << ( uint32_t ) i );
        }
    }

    return q;
}

/* Compute round-half-away-from-zero signed Q16.16 mean, clamped to int32_t. */
static hp_q16_t hp_mean_q16_rounded( int64_t sum_q16, uint32_t count )
{
    if( count == 0U )
    {
        return 0;
    }

    const uint8_t neg = ( sum_q16 < 0 ) ? 1U : 0U;
    uint64_t mag = ( neg != 0U )
        ? ( ( uint64_t )( -( sum_q16 + 1 ) ) + 1ULL )
        : ( uint64_t ) sum_q16;

    mag += ( uint64_t )( count >> 1U );
    const uint64_t q = hp_udiv64_u32( mag, count );

    if( neg == 0U )
    {
        return ( q > ( uint64_t ) INT32_MAX ) ? HP_Q16_MAX : ( hp_q16_t ) q;
    }

    if( q >= 0x80000000ULL )
    {
        return HP_Q16_MIN;
    }

    return -( hp_q16_t ) q;
}

void hp_classify_reset_window( hp_classify_state_t *st )
{
    if( st == NULL )
    {
        return;
    }

    st->window_start_us = 0U;
    st->window_end_us   = 0U;
    st->has_window      = 0U;
    st->window_count    = 0U;
    st->sum_metric_q16  = 0;

    for( uint32_t i = 0U; i < HP_CLASS_COUNT; i++ )
    {
        st->class_counts[ i ] = 0U;
    }

    for( uint32_t i = 0U; i < HP_HIST_BINS; i++ )
    {
        st->hist_bins[ i ] = 0U;
    }
}

void hp_classify_init( hp_classify_state_t *st )
{
    if( st == NULL )
    {
        return;
    }

    st->prev_seq            = 0U;
    st->prev_timestamp_us   = 0U;
    st->has_prev            = 0U;
    st->classified_total    = 0U;
    st->seq_gap_count       = 0U;
    st->time_reversal_count = 0U;
    st->overflow_count      = 0U;

    hp_classify_reset_window( st );
}

void hp_classify_event( hp_classify_state_t *st,
                        const hp_pulse_event_t *evt,
                        uint8_t ring_overflow_pending,
                        hp_class_record_t *out )
{
    uint16_t flags = HP_FLAG_NONE;
    uint8_t time_reversal = 0U;
    uint32_t dt_us = 0U;
    uint8_t cls = ( uint8_t ) HP_CLASS_UNKNOWN;

    if( ( st == NULL ) || ( evt == NULL ) || ( out == NULL ) )
    {
        return;
    }

    /* 1. Sequence, wrap-aware timestamp & overflow flags (non-short-circuiting). */
    if( st->has_prev != 0U )
    {
        if( evt->seq != ( uint32_t )( st->prev_seq + 1U ) )
        {
            flags |= HP_FLAG_SEQ_GAP;
            st->seq_gap_count = hp_sat_inc_u32( st->seq_gap_count );
        }

        dt_us = ( uint32_t )( evt->timestamp_us - st->prev_timestamp_us );
        if( ( int32_t ) dt_us < 0 )
        {
            flags |= HP_FLAG_TIME_REVERSAL;
            time_reversal = 1U;
            st->time_reversal_count = hp_sat_inc_u32( st->time_reversal_count );
        }
    }

    if( ring_overflow_pending != 0U )
    {
        flags |= HP_FLAG_RING_OVERFLOW;
    }

    /* 2. Saturation & range artifact. */
    if( ( ( evt->flags & ( HP_EVT_FLAG_SAT_CH_A | HP_EVT_FLAG_SAT_CH_B ) ) != 0U ) ||
        ( evt->ch_a_q16 > HP_ART_VOL_MAX_Q16 ) ||
        ( evt->ch_b_q16 > HP_OPT_MAX_Q16 ) )
    {
        flags |= HP_FLAG_SATURATED;
        cls = ( uint8_t ) HP_CLASS_ARTIFACT;
    }
    else if( ( evt->ch_a_q16 < 0 ) || ( evt->ch_b_q16 < 0 ) )
    {
        cls = ( uint8_t ) HP_CLASS_ARTIFACT;
    }
    else if( ( evt->width_us < HP_WIDTH_MIN_US ) || ( evt->width_us > HP_WIDTH_MAX_US ) )
    {
        flags |= HP_FLAG_INVALID_WIDTH;
        cls = ( uint8_t ) HP_CLASS_ARTIFACT;
    }
    /* 3. Coincidence (front-end hint or inter-arrival < HP_DEAD_TIME_US). */
    else if( ( ( evt->flags & HP_EVT_FLAG_COINC_HINT ) != 0U ) ||
             ( ( st->has_prev != 0U ) && ( time_reversal == 0U ) && ( dt_us < HP_DEAD_TIME_US ) ) )
    {
        flags |= HP_FLAG_COINCIDENCE;
        cls = ( uint8_t ) HP_CLASS_COINCIDENCE;
    }
    /* 4. Debris (< 2.0 fL). */
    else if( evt->ch_a_q16 < HP_DEBRIS_VOL_MAX_Q16 )
    {
        flags |= HP_FLAG_BELOW_THRESHOLD;
        cls = ( uint8_t ) HP_CLASS_DEBRIS;
    }
    /* 5. Platelet ([2.0, 20.0] fL and optical <= 10.0). */
    else if( ( evt->ch_a_q16 >= HP_PLT_VOL_MIN_Q16 ) &&
             ( evt->ch_a_q16 <= HP_PLT_VOL_MAX_Q16 ) &&
             ( evt->ch_b_q16 <= HP_OPT_PLT_MAX_Q16 ) )
    {
        cls = ( uint8_t ) HP_CLASS_PLT;
    }
    /* 6. WBC (checked before RBC for optical overlap). */
    else if( ( ( evt->ch_a_q16 >= HP_WBC_VOL_MIN_Q16 ) &&
               ( evt->ch_a_q16 <= HP_WBC_VOL_MAX_Q16 ) ) ||
             ( ( evt->ch_a_q16 >= HP_RBC_VOL_MIN_Q16 ) &&
               ( evt->ch_a_q16 < HP_RBC_VOL_MAX_Q16 ) &&
               ( evt->ch_b_q16 >= HP_OPT_WBC_MIN_Q16 ) ) )
    {
        cls = ( uint8_t ) HP_CLASS_WBC;
    }
    /* 7. RBC ([36.0, 160.0) fL and optical < 20.0). */
    else if( ( evt->ch_a_q16 >= HP_RBC_VOL_MIN_Q16 ) &&
             ( evt->ch_a_q16 < HP_RBC_VOL_MAX_Q16 ) &&
             ( evt->ch_b_q16 < HP_OPT_WBC_MIN_Q16 ) )
    {
        cls = ( uint8_t ) HP_CLASS_RBC;
    }
    /* 8. Fallback: UNKNOWN. */
    else
    {
        cls = ( uint8_t ) HP_CLASS_UNKNOWN;
    }

    /* Emit canonical 16-byte record. */
    out->seq          = evt->seq;
    out->timestamp_us = evt->timestamp_us;
    out->metric_q16   = evt->ch_a_q16;
    out->class_code   = cls;
    out->reserved     = 0U;
    out->flags        = flags;

    /* 9. Unconditional continuity & window statistics update. */
    st->prev_seq          = evt->seq;
    st->prev_timestamp_us = evt->timestamp_us;
    st->has_prev          = 1U;

    if( st->has_window == 0U )
    {
        st->window_start_us = evt->timestamp_us;
        st->has_window      = 1U;
    }
    st->window_end_us = evt->timestamp_us;

    st->classified_total    = hp_sat_inc_u32( st->classified_total );
    st->window_count        = hp_sat_inc_u32( st->window_count );
    st->class_counts[ cls ] = hp_sat_inc_u32( st->class_counts[ cls ] );
    st->sum_metric_q16     += ( int64_t ) out->metric_q16;

    const uint32_t bin = hp_q16_hist_bin( out->metric_q16 );
    if( st->hist_bins[ bin ] < UINT32_MAX )
    {
        st->hist_bins[ bin ] += 1U;
    }
    else
    {
        st->overflow_count = hp_sat_inc_u32( st->overflow_count );
    }
}

void hp_classify_build_telemetry( const hp_classify_state_t *st,
                                  uint32_t frame_seq,
                                  uint32_t drop_count,
                                  uint32_t ring_overflow_count,
                                  hp_telemetry_frame_t *out )
{
    if( ( st == NULL ) || ( out == NULL ) )
    {
        return;
    }

    out->magic           = HP_TELEMETRY_MAGIC;
    out->version         = HP_TELEMETRY_VERSION;
    out->payload_len     = HP_TELEMETRY_PAYLOAD_LEN;
    out->frame_seq       = frame_seq;
    out->window_start_us = st->window_start_us;
    out->window_end_us   = st->window_end_us;

    for( uint32_t i = 0U; i < HP_CLASS_COUNT; i++ )
    {
        out->class_counts[ i ] = st->class_counts[ i ];
    }

    out->raw_total      = st->window_count;
    out->drop_count     = drop_count;
    out->overflow_count = hp_sat_add_u32( st->overflow_count, ring_overflow_count );

    for( uint32_t i = 0U; i < HP_HIST_BINS; i++ )
    {
        out->hist_bins[ i ] = st->hist_bins[ i ];
    }

    /* Window mean metric in Q16.16 (round-half-away-from-zero). */
    out->mean_metric_q16 = hp_mean_q16_rounded( st->sum_metric_q16, st->window_count );

    /* Second-order dead-time correction in Q16.16 (r*tau clamped to [0, 0.50]). */
    const uint32_t window_us = ( uint32_t )( st->window_end_us - st->window_start_us );
    hp_q16_t rt_q16 = 0;

    if( ( st->window_count > 0U ) && ( window_us > 0U ) && ( window_us < 0x80000000U ) )
    {
        const uint64_t num = ( uint64_t ) st->window_count *
                             ( uint64_t ) HP_DEAD_TIME_US *
                             ( uint64_t ) HP_Q16_ONE +
                             ( uint64_t )( window_us >> 1U );
        const uint64_t rt_raw = hp_udiv64_u32( num, window_us );
        rt_q16 = ( rt_raw > ( uint64_t ) HP_RT_MAX_Q16 )
            ? HP_RT_MAX_Q16
            : ( hp_q16_t ) rt_raw;
    }

    const hp_q16_t rt2_q16    = hp_q16_mul_sat( rt_q16, rt_q16, NULL );
    const hp_q16_t factor_q16 = hp_q16_add_sat(
        hp_q16_add_sat( HP_Q16_ONE, rt_q16, NULL ),
        rt2_q16,
        NULL );

    const uint64_t corr64 =
        ( ( ( uint64_t ) st->window_count * ( uint64_t )( uint32_t ) factor_q16 ) +
          ( 1ULL << ( HP_Q16_SHIFT - 1U ) ) ) >> HP_Q16_SHIFT;

    uint32_t corrected = ( corr64 > ( uint64_t ) UINT32_MAX )
        ? UINT32_MAX
        : ( uint32_t ) corr64;
    if( corrected < st->window_count )
    {
        corrected = st->window_count;
    }

    out->corrected_total = corrected;
    out->index_q16       = factor_q16;
    out->crc32           = hp_crc32_frame( out );
}
