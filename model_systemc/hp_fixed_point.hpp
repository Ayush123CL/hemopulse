#ifndef HP_FIXED_POINT_HPP
#define HP_FIXED_POINT_HPP

#include <cstdint>
#include <limits>

#include "hp_contract_types.hpp"

namespace hp {

// Saturating unsigned 32-bit add helper.
inline uint32_t hp_u32_add_sat(uint32_t a, uint32_t b) noexcept {
    if (b > (std::numeric_limits<uint32_t>::max() - a)) {
        return std::numeric_limits<uint32_t>::max();
    }
    return a + b;
}

// Saturating signed 64-bit add helper (avoids signed overflow UB).
inline int64_t hp_i64_add_sat(int64_t a, int64_t b) noexcept {
    if (b > 0 && a > (std::numeric_limits<int64_t>::max() - b)) {
        return std::numeric_limits<int64_t>::max();
    }
    if (b < 0 && a < (std::numeric_limits<int64_t>::min() - b)) {
        return std::numeric_limits<int64_t>::min();
    }
    return a + b;
}

// Section 3.2.1: Saturating Q16.16 add.
inline hp_q16_t hp_q16_add_sat(hp_q16_t a, hp_q16_t b, bool* saturated = nullptr) noexcept {
    const int64_t sum = static_cast<int64_t>(a) + static_cast<int64_t>(b);
    if (sum > static_cast<int64_t>(HP_Q16_MAX)) {
        if (saturated != nullptr) {
            *saturated = true;
        }
        return HP_Q16_MAX;
    }
    if (sum < static_cast<int64_t>(HP_Q16_MIN)) {
        if (saturated != nullptr) {
            *saturated = true;
        }
        return HP_Q16_MIN;
    }
    return static_cast<hp_q16_t>(sum);
}

// Section 3.2.2: Saturating Q16.16 subtract.
inline hp_q16_t hp_q16_sub_sat(hp_q16_t a, hp_q16_t b, bool* saturated = nullptr) noexcept {
    const int64_t diff = static_cast<int64_t>(a) - static_cast<int64_t>(b);
    if (diff > static_cast<int64_t>(HP_Q16_MAX)) {
        if (saturated != nullptr) {
            *saturated = true;
        }
        return HP_Q16_MAX;
    }
    if (diff < static_cast<int64_t>(HP_Q16_MIN)) {
        if (saturated != nullptr) {
            *saturated = true;
        }
        return HP_Q16_MIN;
    }
    return static_cast<hp_q16_t>(diff);
}

// Section 3.2.3: Saturating Q16.16 multiply (round half away from zero, unsigned shift).
inline hp_q16_t hp_q16_mul_sat(hp_q16_t a, hp_q16_t b, bool* saturated = nullptr) noexcept {
    const int64_t prod = static_cast<int64_t>(a) * static_cast<int64_t>(b);
    const bool neg = (prod < 0);
    uint64_t mag = neg ? (static_cast<uint64_t>(-(prod + 1)) + 1ULL)
                       : static_cast<uint64_t>(prod);
    mag += static_cast<uint64_t>(HP_Q16_HALF);
    mag >>= 16U;

    if (!neg && mag > static_cast<uint64_t>(HP_Q16_MAX)) {
        if (saturated != nullptr) {
            *saturated = true;
        }
        return HP_Q16_MAX;
    }
    if (neg && mag >= 0x80000000ULL) {
        if (mag > 0x80000000ULL && saturated != nullptr) {
            *saturated = true;
        }
        return HP_Q16_MIN;
    }
    return neg ? -static_cast<hp_q16_t>(mag) : static_cast<hp_q16_t>(mag);
}

// Section 3.2.4: Division-free scaling by a precomputed Q16.16 reciprocal.
inline hp_q16_t hp_q16_div_recip_sat(hp_q16_t num,
                                     hp_q16_t recip_q16,
                                     bool* saturated = nullptr,
                                     bool* div_guard = nullptr) noexcept {
    if (recip_q16 == 0) {
        if (div_guard != nullptr) {
            *div_guard = true;
        }
        return 0;
    }
    return hp_q16_mul_sat(num, recip_q16, saturated);
}

// Exact unsigned 64-by-32 restoring division without 64-bit / or % operators.
// Precondition: den > 0.
inline uint64_t hp_u64_div_u32(uint64_t num, uint32_t den) noexcept {
    uint64_t quot = 0ULL;
    uint64_t rem = 0ULL;
    const uint64_t den64 = static_cast<uint64_t>(den);
    for (int bit = 63; bit >= 0; --bit) {
        rem = (rem << 1U) | ((num >> static_cast<unsigned>(bit)) & 1ULL);
        if (rem >= den64) {
            rem -= den64;
            quot |= (1ULL << static_cast<unsigned>(bit));
        }
    }
    return quot;
}

// Section 3.2.5: Unsigned round-half-away-from-zero division by uint32_t denominator.
// Returns 0 and sets div_guard when den == 0U.
inline uint64_t hp_u64_div_round_u32(uint64_t num,
                                     uint32_t den,
                                     bool* div_guard = nullptr) noexcept {
    if (den == 0U) {
        if (div_guard != nullptr) {
            *div_guard = true;
        }
        return 0ULL;
    }
    const uint64_t half_den = static_cast<uint64_t>(den >> 1U);
    const uint64_t adj = (num > (std::numeric_limits<uint64_t>::max() - half_den))
                             ? std::numeric_limits<uint64_t>::max()
                             : (num + half_den);
    return hp_u64_div_u32(adj, den);
}

// Section 3.2.5 / 5.3.2: Signed magnitude round-half-away-from-zero mean, clamped to Q16.16.
inline hp_q16_t hp_q16_mean_round_sat(int64_t sum_q16,
                                      uint32_t count,
                                      bool* saturated = nullptr,
                                      bool* div_guard = nullptr) noexcept {
    if (count == 0U) {
        if (div_guard != nullptr) {
            *div_guard = true;
        }
        return 0;
    }
    const bool neg = (sum_q16 < 0);
    const uint64_t mag = neg ? (static_cast<uint64_t>(-(sum_q16 + 1)) + 1ULL)
                             : static_cast<uint64_t>(sum_q16);
    const uint64_t q = hp_u64_div_round_u32(mag, count, div_guard);
    if (!neg && q > static_cast<uint64_t>(HP_Q16_MAX)) {
        if (saturated != nullptr) {
            *saturated = true;
        }
        return HP_Q16_MAX;
    }
    if (neg && q >= 0x80000000ULL) {
        if (q > 0x80000000ULL && saturated != nullptr) {
            *saturated = true;
        }
        return HP_Q16_MIN;
    }
    return neg ? -static_cast<hp_q16_t>(q) : static_cast<hp_q16_t>(q);
}

// Section 5.3.1: Shift-only histogram bin index for [0.0, 512.0) fL, 16.0 fL/bin.
inline uint32_t hp_hist_bin_index(hp_q16_t metric_q16) noexcept {
    if (metric_q16 <= HP_HIST_MIN_Q16) {
        return 0U;
    }
    const int64_t delta = static_cast<int64_t>(metric_q16) - static_cast<int64_t>(HP_HIST_MIN_Q16);
    const uint32_t idx = static_cast<uint32_t>(delta) >> HP_HIST_SHIFT;
    return (idx >= HP_HIST_BINS) ? (HP_HIST_BINS - 1U) : idx;
}

}  // namespace hp

#endif  // HP_FIXED_POINT_HPP
