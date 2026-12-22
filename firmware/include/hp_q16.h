/*
 * HemoPulse — Header-Only Q16.16 Fixed-Point Helpers (C11, freestanding)
 * Contract version: 1.0.1 (docs/CONTRACT.md §3 & §5.3)
 *
 * Strict invariants:
 *   - Zero float / double / libm
 *   - Zero int64_t / uint64_t division (avoids __aeabi_ldivmod)
 *   - Zero signed integer overflow and zero signed right shifts
 *   - Portable round-half-away-from-zero via unsigned magnitudes
 */

#ifndef HP_Q16_H
#define HP_Q16_H

#include <stddef.h>
#include <stdint.h>

#include "hp_contract.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Clamp a 64-bit signed intermediate to Q16.16 [INT32_MIN, INT32_MAX]. */
static inline hp_q16_t hp_q16_sat_i64( int64_t val, uint16_t *flags )
{
    if( val > ( int64_t ) HP_Q16_MAX )
    {
        if( flags != NULL )
        {
            *flags |= HP_FLAG_SATURATED;
        }
        return HP_Q16_MAX;
    }

    if( val < ( int64_t ) HP_Q16_MIN )
    {
        if( flags != NULL )
        {
            *flags |= HP_FLAG_SATURATED;
        }
        return HP_Q16_MIN;
    }

    return ( hp_q16_t ) val;
}

/* Saturating Q16.16 addition (CONTRACT.md §3.2.1). */
static inline hp_q16_t hp_q16_add_sat( hp_q16_t a, hp_q16_t b, uint16_t *flags )
{
    const int64_t sum = ( int64_t ) a + ( int64_t ) b;
    return hp_q16_sat_i64( sum, flags );
}

/* Saturating Q16.16 subtraction (CONTRACT.md §3.2.2). */
static inline hp_q16_t hp_q16_sub_sat( hp_q16_t a, hp_q16_t b, uint16_t *flags )
{
    const int64_t diff = ( int64_t ) a - ( int64_t ) b;
    return hp_q16_sat_i64( diff, flags );
}

/*
 * Saturating Q16.16 multiply with portable round-half-away-from-zero
 * (CONTRACT.md §3.2.3).
 *
 * Max |a * b| = 2^62 < 2^63, so prod never overflows int64_t.
 * Uses unsigned magnitude for rounding and shifting to avoid
 * implementation-defined signed right shifts.
 */
static inline hp_q16_t hp_q16_mul_sat( hp_q16_t a, hp_q16_t b, uint16_t *flags )
{
    const int64_t prod = ( int64_t ) a * ( int64_t ) b;
    const uint8_t neg = ( prod < 0 ) ? 1U : 0U;
    uint64_t mag = ( neg != 0U )
        ? ( ( uint64_t )( -( prod + 1 ) ) + 1ULL )
        : ( uint64_t ) prod;

    /* Round half away from zero and scale down by 2^16. */
    mag += ( 1ULL << ( HP_Q16_SHIFT - 1U ) );
    mag >>= HP_Q16_SHIFT;

    if( neg == 0U )
    {
        if( mag > ( uint64_t ) INT32_MAX )
        {
            if( flags != NULL )
            {
                *flags |= HP_FLAG_SATURATED;
            }
            return HP_Q16_MAX;
        }
        return ( hp_q16_t ) mag;
    }

    if( mag >= 0x80000000ULL )
    {
        if( ( mag > 0x80000000ULL ) && ( flags != NULL ) )
        {
            *flags |= HP_FLAG_SATURATED;
        }
        return HP_Q16_MIN;
    }

    return -( hp_q16_t ) mag;
}

/*
 * Division-free scaling via precomputed Q16.16 reciprocal
 * (CONTRACT.md §3.2.4). Zero reciprocal guards against invalid divisor.
 */
static inline hp_q16_t hp_q16_div_recip_sat( hp_q16_t num,
                                             hp_q16_t recip_q16,
                                             uint16_t *flags )
{
    if( recip_q16 == 0 )
    {
        if( flags != NULL )
        {
            *flags |= HP_FLAG_DIV_GUARD;
        }
        return 0;
    }

    return hp_q16_mul_sat( num, recip_q16, flags );
}

/* Convert signed integer to Q16.16 with saturation (avoids signed left-shift). */
static inline hp_q16_t hp_q16_from_int_sat( int32_t x, uint16_t *flags )
{
    const int64_t scaled = ( int64_t ) x * ( int64_t ) HP_Q16_ONE;
    return hp_q16_sat_i64( scaled, flags );
}

/* Convert Q16.16 to signed integer using round-half-away-from-zero. */
static inline int32_t hp_q16_to_int_round( hp_q16_t x )
{
    const uint8_t neg = ( x < 0 ) ? 1U : 0U;
    uint32_t mag = ( neg != 0U )
        ? ( ( uint32_t )( -( x + 1 ) ) + 1U )
        : ( uint32_t ) x;

    mag += ( uint32_t ) HP_Q16_HALF;
    mag >>= HP_Q16_SHIFT;

    if( ( neg != 0U ) && ( mag >= 0x8000U ) )
    {
        return -( int32_t ) mag;
    }

    return ( neg != 0U ) ? -( int32_t ) mag : ( int32_t ) mag;
}

/*
 * Shift-only histogram bin index (zero division; CONTRACT.md §5.3.1).
 * Maps metric_q16 in [0.0, 512.0) fL across 32 bins of 16.0 fL each,
 * clamping below min to 0 and at/above max to HP_HIST_BINS - 1.
 */
static inline uint32_t hp_q16_hist_bin( hp_q16_t metric_q16 )
{
    if( metric_q16 <= HP_HIST_MIN_Q16 )
    {
        return 0U;
    }

    const uint32_t offset = ( uint32_t )( ( int64_t ) metric_q16 - ( int64_t ) HP_HIST_MIN_Q16 );
    const uint32_t idx = offset >> HP_HIST_SHIFT;

    return ( idx >= HP_HIST_BINS ) ? ( HP_HIST_BINS - 1U ) : idx;
}

#ifdef __cplusplus
}
#endif

#endif /* HP_Q16_H */
