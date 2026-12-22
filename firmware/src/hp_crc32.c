/*
 * HemoPulse — IEEE 802.3 CRC-32 Implementation (C11, freestanding)
 * Zero heap, zero lookup table RAM/ROM bloat, zero floats.
 */

#include "hp_crc32.h"

uint32_t hp_crc32_compute( const uint8_t *data, size_t len )
{
    uint32_t crc = HP_CRC32_INIT;

    if( data == NULL )
    {
        return 0U;
    }

    for( size_t i = 0U; i < len; i++ )
    {
        crc ^= ( uint32_t ) data[ i ];
        for( uint32_t bit = 0U; bit < 8U; bit++ )
        {
            const uint32_t mask = ( uint32_t ) -( int32_t )( crc & 1U );
            crc = ( crc >> 1U ) ^ ( HP_CRC32_POLY & mask );
        }
    }

    return crc ^ HP_CRC32_XOROUT;
}

uint32_t hp_crc32_frame( const hp_telemetry_frame_t *frame )
{
    if( frame == NULL )
    {
        return 0U;
    }

    return hp_crc32_compute( ( const uint8_t * ) frame,
                             offsetof( hp_telemetry_frame_t, crc32 ) );
}
