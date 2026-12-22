/*
 * HemoPulse — Lock-Free SPSC Ring Buffers (C11, freestanding, zero mutexes)
 * Contract version: 1.0.1 (docs/CONTRACT.md §6 & §8)
 *
 * Single-producer, single-consumer power-of-two rings with free-running
 * monotonic indices (all capacity slots usable) and acquire/release
 * atomic ordering. Overflow policy: drop-newest fail-safe, never corrupt
 * unread slots, increment explicit drop & overflow counters, and latch
 * HP_FLAG_RING_OVERFLOW pending flag for the consumer.
 */

#ifndef HP_RING_H
#define HP_RING_H

#include <stddef.h>
#include <stdint.h>

#include "hp_contract.h"

#ifdef __cplusplus
extern "C" {
#endif

static inline uint32_t hp_u32_inc_sat( uint32_t v )
{
    return ( v < UINT32_MAX ) ? ( v + 1U ) : UINT32_MAX;
}

#define HP_DEFINE_SPSC_RING( NAME, ELEM_TYPE, CAP )                                     \
    _Static_assert( ( ( CAP ) != 0U ) && ( ( ( CAP ) & ( ( CAP ) - 1U ) ) == 0U ),      \
                    #NAME " capacity must be a non-zero power of two" );                \
                                                                                        \
    typedef struct NAME                                                                 \
    {                                                                                   \
        ELEM_TYPE slots[ CAP ];                                                         \
        volatile uint32_t head;                                                         \
        volatile uint32_t tail;                                                         \
        uint32_t rx_total;                                                              \
        uint32_t enqueued_total;                                                        \
        uint32_t drop_count;                                                            \
        uint32_t overflow_count;                                                        \
        volatile uint32_t overflow_pending;                                             \
    } NAME##_t;                                                                         \
                                                                                        \
    static inline void NAME##_init( NAME##_t *r )                                       \
    {                                                                                   \
        r->head             = 0U;                                                       \
        r->tail             = 0U;                                                       \
        r->rx_total         = 0U;                                                       \
        r->enqueued_total   = 0U;                                                       \
        r->drop_count       = 0U;                                                       \
        r->overflow_count   = 0U;                                                       \
        r->overflow_pending = 0U;                                                       \
    }                                                                                   \
                                                                                        \
    static inline uint32_t NAME##_count( const NAME##_t *r )                            \
    {                                                                                   \
        const uint32_t head = __atomic_load_n( &r->head, __ATOMIC_ACQUIRE );            \
        const uint32_t tail = __atomic_load_n( &r->tail, __ATOMIC_ACQUIRE );            \
        return ( uint32_t )( head - tail );                                             \
    }                                                                                   \
                                                                                        \
    static inline uint8_t NAME##_push( NAME##_t *r, const ELEM_TYPE *item )             \
    {                                                                                   \
        const uint32_t head = r->head;                                                  \
        const uint32_t tail = __atomic_load_n( &r->tail, __ATOMIC_ACQUIRE );            \
        r->rx_total = hp_u32_inc_sat( r->rx_total );                                    \
                                                                                        \
        if( ( uint32_t )( head - tail ) >= ( CAP ) )                                    \
        {                                                                               \
            r->drop_count     = hp_u32_inc_sat( r->drop_count );                        \
            r->overflow_count = hp_u32_inc_sat( r->overflow_count );                    \
            __atomic_store_n( &r->overflow_pending, 1U, __ATOMIC_RELEASE );             \
            return 0U;                                                                  \
        }                                                                               \
                                                                                        \
        r->slots[ head & ( ( CAP ) - 1U ) ] = *item;                                    \
        r->enqueued_total = hp_u32_inc_sat( r->enqueued_total );                        \
        __atomic_store_n( &r->head, head + 1U, __ATOMIC_RELEASE );                      \
        return 1U;                                                                      \
    }                                                                                   \
                                                                                        \
    static inline uint8_t NAME##_pop( NAME##_t *r, ELEM_TYPE *out )                     \
    {                                                                                   \
        const uint32_t tail = r->tail;                                                  \
        const uint32_t head = __atomic_load_n( &r->head, __ATOMIC_ACQUIRE );            \
                                                                                        \
        if( ( uint32_t )( head - tail ) == 0U )                                         \
        {                                                                               \
            return 0U;                                                                  \
        }                                                                               \
                                                                                        \
        *out = r->slots[ tail & ( ( CAP ) - 1U ) ];                                     \
        __atomic_store_n( &r->tail, tail + 1U, __ATOMIC_RELEASE );                      \
        return 1U;                                                                      \
    }                                                                                   \
                                                                                        \
    static inline uint8_t NAME##_take_overflow_latch( NAME##_t *r )                     \
    {                                                                                   \
        return ( uint8_t ) __atomic_exchange_n( &r->overflow_pending,                   \
                                                0U,                                     \
                                                __ATOMIC_ACQ_REL );                     \
    }

HP_DEFINE_SPSC_RING( hp_event_ring, hp_pulse_event_t, HP_EVENT_RING_CAP )
HP_DEFINE_SPSC_RING( hp_class_ring, hp_class_record_t, HP_CLASS_RING_CAP )

#ifdef __cplusplus
}
#endif

#endif /* HP_RING_H */
