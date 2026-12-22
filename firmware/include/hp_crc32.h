/*
 * HemoPulse — IEEE 802.3 CRC-32 Interface (C11, freestanding)
 * Contract version: 1.0.1 (docs/CONTRACT.md §4.5)
 *
 * Reflected polynomial 0xEDB88320U, init 0xFFFFFFFFU, xorout 0xFFFFFFFFU.
 * Computed strictly over hp_telemetry_frame_t bytes 0..199 (excluding crc32
 * and firmware-only hp_health_record_t).
 */

#ifndef HP_CRC32_H
#define HP_CRC32_H

#include <stddef.h>
#include <stdint.h>

#include "hp_contract.h"

#ifdef __cplusplus
extern "C" {
#endif

uint32_t hp_crc32_compute( const uint8_t *data, size_t len );
uint32_t hp_crc32_frame( const hp_telemetry_frame_t *frame );

#ifdef __cplusplus
}
#endif

#endif /* HP_CRC32_H */
