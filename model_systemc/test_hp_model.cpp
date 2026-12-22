#include <cstdint>
#include <cstdio>
#include <cstring>
#include <limits>

#include "hp_contract_types.hpp"
#include "hp_fixed_point.hpp"
#include "hp_model.hpp"

namespace {

int g_failures = 0;

void check_true(bool cond, const char* expr, int line) {
    if (!cond) {
        std::printf("FAIL line %d: %s\n", line, expr);
        ++g_failures;
    }
}

void check_eq_u32(uint32_t got, uint32_t exp, const char* label, int line) {
    if (got != exp) {
        std::printf("FAIL line %d: %s got=0x%08X (%u) exp=0x%08X (%u)\n",
                    line, label, got, got, exp, exp);
        ++g_failures;
    }
}

void check_eq_i32(int32_t got, int32_t exp, const char* label, int line) {
    if (got != exp) {
        std::printf("FAIL line %d: %s got=0x%08X (%d) exp=0x%08X (%d)\n",
                    line, label,
                    static_cast<uint32_t>(got), got,
                    static_cast<uint32_t>(exp), exp);
        ++g_failures;
    }
}

void check_eq_u16(uint16_t got, uint16_t exp, const char* label, int line) {
    if (got != exp) {
        std::printf("FAIL line %d: %s got=0x%04X exp=0x%04X\n",
                    line, label, static_cast<unsigned>(got), static_cast<unsigned>(exp));
        ++g_failures;
    }
}

void check_eq_u8(uint8_t got, uint8_t exp, const char* label, int line) {
    if (got != exp) {
        std::printf("FAIL line %d: %s got=%u exp=%u\n",
                    line, label, static_cast<unsigned>(got), static_cast<unsigned>(exp));
        ++g_failures;
    }
}

void check_eq_u64(uint64_t got, uint64_t exp, const char* label, int line) {
    if (got != exp) {
        std::printf("FAIL line %d: %s got=%llu exp=%llu\n",
                    line, label,
                    static_cast<unsigned long long>(got),
                    static_cast<unsigned long long>(exp));
        ++g_failures;
    }
}

#define CHECK(expr) check_true((expr), #expr, __LINE__)
#define CHECK_U32(got, exp) check_eq_u32((got), (exp), #got, __LINE__)
#define CHECK_I32(got, exp) check_eq_i32((got), (exp), #got, __LINE__)
#define CHECK_U16(got, exp) check_eq_u16((got), (exp), #got, __LINE__)
#define CHECK_U8(got, exp) check_eq_u8((got), (exp), #got, __LINE__)
#define CHECK_U64(got, exp) check_eq_u64((got), (exp), #got, __LINE__)

void test_crc32_standard() {
    const char* msg = "123456789";
    const uint32_t crc = hp::hp_crc32_ieee(reinterpret_cast<const uint8_t*>(msg), std::strlen(msg));
    CHECK_U32(crc, 0xCBF43926U);
    std::printf("[PASS] test_crc32_standard (crc=0x%08X)\n", crc);
}

void test_smoke_burst() {
    // Input sequence verbatim from docs/SMOKE_VECTORS.md.
    const hp::hp_pulse_event_t events[7] = {
        {0U, 100U, 0x00010000, 0x00010000, 6U, 0x0000U},
        {1U, 200U, 0x000A0000, 0x00030000, 8U, 0x0000U},
        {2U, 300U, 0x005A0000, 0x00050000, 12U, 0x0000U},
        {3U, 400U, 0x006E0000, 0x00190000, 14U, 0x0000U},
        {4U, 500U, 0x00DC0000, 0x000F0000, 20U, 0x0000U},
        {5U, 510U, 0x005A0000, 0x00050000, 12U, 0x0000U},
        {6U, 700U, 0x01F40000, 0x00050000, 12U, 0x0000U},
    };

    // Expected per-event outputs derived from docs/CONTRACT.md Section 5.2:
    //   seq 0: ch_a=1.0 fL < 2.0 fL (HP_DEBRIS_VOL_MAX_Q16) -> Sec. 5.2 Rule 4 (DEBRIS, BELOW_THRESHOLD)
    //   seq 1: ch_a=10.0 fL in [2.0, 20.0], ch_b=3.0 <= 10.0 -> Sec. 5.2 Rule 5 (PLT, NONE)
    //   seq 2: ch_a=90.0 fL in [36.0, 160.0), ch_b=5.0 < 20.0 -> Sec. 5.2 Rule 7 (RBC, NONE)
    //   seq 3: ch_a=110.0 fL in [36.0, 160.0), ch_b=25.0 >= 20.0 -> Sec. 5.2 Rule 6 (WBC, NONE)
    //   seq 4: ch_a=220.0 fL in [160.0, 450.0] -> Sec. 5.2 Rule 6 (WBC, NONE)
    //   seq 5: dt_us = 510 - 500 = 10 < HP_DEAD_TIME_US (15) -> Sec. 5.2 Rule 3 (COINCIDENCE, COINCIDENCE)
    //   seq 6: ch_a=500.0 fL > HP_ART_VOL_MAX_Q16 (450.0) -> Sec. 5.2 Rule 2 (ARTIFACT, SATURATED)
    const uint8_t exp_class[7] = {
        hp::HP_CLASS_DEBRIS,
        hp::HP_CLASS_PLT,
        hp::HP_CLASS_RBC,
        hp::HP_CLASS_WBC,
        hp::HP_CLASS_WBC,
        hp::HP_CLASS_COINCIDENCE,
        hp::HP_CLASS_ARTIFACT,
    };
    const uint16_t exp_flags[7] = {
        hp::HP_FLAG_BELOW_THRESHOLD,
        hp::HP_FLAG_NONE,
        hp::HP_FLAG_NONE,
        hp::HP_FLAG_NONE,
        hp::HP_FLAG_NONE,
        hp::HP_FLAG_COINCIDENCE,
        hp::HP_FLAG_SATURATED,
    };

    hp::HemoPulseModel model;
    for (std::size_t i = 0U; i < 7U; ++i) {
        const hp::hp_class_record_t rec = model.classify_event(events[i]);
        CHECK_U32(rec.seq, events[i].seq);
        CHECK_U32(rec.timestamp_us, events[i].timestamp_us);
        CHECK_I32(rec.metric_q16, events[i].ch_a_q16);
        CHECK_U8(rec.class_code, exp_class[i]);
        CHECK_U8(rec.reserved, 0U);
        CHECK_U16(rec.flags, exp_flags[i]);
        std::printf("  evt seq=%u ts=%u metric=0x%08X class=%u flags=0x%04X\n",
                    rec.seq, rec.timestamp_us, static_cast<uint32_t>(rec.metric_q16),
                    static_cast<unsigned>(rec.class_code), static_cast<unsigned>(rec.flags));
    }

    const hp::hp_telemetry_frame_t frame = model.build_telemetry_frame(0U, 0U, 0U);
    CHECK_U32(frame.magic, 0x48505431U);
    CHECK_U16(frame.version, 0x0100U);
    CHECK_U16(frame.payload_len, 192U);
    CHECK_U32(frame.frame_seq, 0U);
    CHECK_U32(frame.window_start_us, 100U);
    CHECK_U32(frame.window_end_us, 700U);
    CHECK_U32(frame.raw_total, 7U);
    CHECK_U32(frame.drop_count, 0U);
    CHECK_U32(frame.overflow_count, 0U);
    CHECK_I32(frame.mean_metric_q16, 0x0091DB6E);
    CHECK_U32(frame.corrected_total, 8U);
    CHECK_U32(frame.crc32, 0x2EDD821BU);

    // Verify explicit little-endian serialization & CRC-32 over serialized bytes 0..199.
    uint8_t wire[hp::HP_FRAME_SIZE]{};
    hp::hp_serialize_telemetry_frame(frame, wire);
    CHECK(wire[0] == 0x31U && wire[1] == 0x54U && wire[2] == 0x50U && wire[3] == 0x48U);
    CHECK(wire[4] == 0x00U && wire[5] == 0x01U);
    CHECK(wire[6] == 0xC0U && wire[7] == 0x00U);
    CHECK_U32(hp::hp_crc32_ieee(wire, hp::HP_FRAME_CRC_OFFSET), frame.crc32);
    const uint32_t wire_crc =
        static_cast<uint32_t>(wire[200]) |
        (static_cast<uint32_t>(wire[201]) << 8U) |
        (static_cast<uint32_t>(wire[202]) << 16U) |
        (static_cast<uint32_t>(wire[203]) << 24U);
    CHECK_U32(wire_crc, 0x2EDD821BU);

    std::printf("[PASS] test_smoke_burst (mean=0x%08X corrected=%u index=0x%08X crc32=0x%08X)\n",
                static_cast<uint32_t>(frame.mean_metric_q16),
                frame.corrected_total,
                static_cast<uint32_t>(frame.index_q16),
                frame.crc32);
}

void test_timestamp_wraparound_and_coincidence_gaps() {
    // Wraparound across UINT32_MAX: gap = 6 us -> coincidence, NOT time reversal.
    {
        hp::HemoPulseModel model;
        const hp::hp_pulse_event_t e0{0xFFFFFFFFU, 0xFFFFFFFFU, 0x005A0000, 0x00050000, 12U, 0U};
        const hp::hp_pulse_event_t e1{0x00000000U, 0x00000005U, 0x005A0000, 0x00050000, 12U, 0U};
        const auto r0 = model.classify_event(e0);
        const auto r1 = model.classify_event(e1);
        CHECK_U8(r0.class_code, hp::HP_CLASS_RBC);
        CHECK_U16(r0.flags, hp::HP_FLAG_NONE);
        CHECK_U8(r1.class_code, hp::HP_CLASS_COINCIDENCE);
        CHECK_U16(r1.flags, hp::HP_FLAG_COINCIDENCE);  // No SEQ_GAP on seq wrap, no TIME_REVERSAL on ts wrap.
    }

    // Wraparound across UINT32_MAX: gap = 33 us -> normal RBC, NOT coincidence, NOT time reversal.
    {
        hp::HemoPulseModel model;
        const hp::hp_pulse_event_t e0{10U, 0xFFFFFFF0U, 0x005A0000, 0x00050000, 12U, 0U};
        const hp::hp_pulse_event_t e1{11U, 0x00000011U, 0x005A0000, 0x00050000, 12U, 0U};
        (void)model.classify_event(e0);
        const auto r1 = model.classify_event(e1);
        CHECK_U8(r1.class_code, hp::HP_CLASS_RBC);
        CHECK_U16(r1.flags, hp::HP_FLAG_NONE);
    }

    // Explicit inter-arrival gaps: 14 us (coincidence), 15 us (normal), 16 us (normal).
    const uint32_t gaps[3] = {14U, 15U, 16U};
    const uint8_t exp_cls[3] = {hp::HP_CLASS_COINCIDENCE, hp::HP_CLASS_RBC, hp::HP_CLASS_RBC};
    const uint16_t exp_flg[3] = {hp::HP_FLAG_COINCIDENCE, hp::HP_FLAG_NONE, hp::HP_FLAG_NONE};
    for (std::size_t i = 0U; i < 3U; ++i) {
        hp::HemoPulseModel model;
        const hp::hp_pulse_event_t e0{0U, 1000U, 0x005A0000, 0x00050000, 12U, 0U};
        const hp::hp_pulse_event_t e1{1U, 1000U + gaps[i], 0x005A0000, 0x00050000, 12U, 0U};
        (void)model.classify_event(e0);
        const auto r1 = model.classify_event(e1);
        CHECK_U8(r1.class_code, exp_cls[i]);
        CHECK_U16(r1.flags, exp_flg[i]);
    }

    // Time reversal must set TIME_REVERSAL and must NOT trigger coincidence.
    {
        hp::HemoPulseModel model;
        const hp::hp_pulse_event_t e0{0U, 1000U, 0x005A0000, 0x00050000, 12U, 0U};
        const hp::hp_pulse_event_t e1{1U, 999U, 0x005A0000, 0x00050000, 12U, 0U};
        (void)model.classify_event(e0);
        const auto r1 = model.classify_event(e1);
        CHECK_U8(r1.class_code, hp::HP_CLASS_RBC);
        CHECK_U16(r1.flags, hp::HP_FLAG_TIME_REVERSAL);
        CHECK_U32(model.time_reversal_count(), 1U);
    }

    std::printf("[PASS] test_timestamp_wraparound_and_coincidence_gaps\n");
}

void test_dead_time_correction_boundaries() {
    // Exact r*tau = 0.50: 100 * 15 / 3000 = 0.50 -> rt=32768, factor=1+0.5+0.25=1.75 (114688), corr=175.
    const auto exact = hp::hp_compute_dead_time_correction(100U, 1000U, 4000U);
    CHECK(!exact.div_guard);
    CHECK(!exact.rt_clamped);
    CHECK(!exact.saturated);
    CHECK_I32(exact.rt_q16, 32768);
    CHECK_I32(exact.factor_q16, 114688);
    CHECK_U32(exact.corrected_total, 175U);

    // Above r*tau = 0.50: 200 * 15 / 3000 = 1.00 -> clamped to rt=32768, factor=114688, corr=350.
    const auto over = hp::hp_compute_dead_time_correction(200U, 0U, 3000U);
    CHECK(!over.div_guard);
    CHECK(over.rt_clamped);
    CHECK_I32(over.rt_q16, 32768);
    CHECK_I32(over.factor_q16, 114688);
    CHECK_U32(over.corrected_total, 350U);

    // Wraparound window across UINT32_MAX: 0xFFFFFF00 -> 0x00000AB8 gives window_us = 3000 us.
    const auto wrapped = hp::hp_compute_dead_time_correction(100U, 0xFFFFFF00U, 0x00000AB8U);
    CHECK(!wrapped.div_guard);
    CHECK_I32(wrapped.rt_q16, 32768);
    CHECK_U32(wrapped.corrected_total, 175U);

    // Guarded cases: raw_total == 0, window_us == 0, window_us >= 0x80000000U.
    const auto g0 = hp::hp_compute_dead_time_correction(0U, 0U, 1000U);
    CHECK(g0.div_guard);
    CHECK_I32(g0.rt_q16, 0);
    CHECK_I32(g0.factor_q16, hp::HP_Q16_ONE);
    CHECK_U32(g0.corrected_total, 0U);

    const auto g1 = hp::hp_compute_dead_time_correction(5U, 500U, 500U);
    CHECK(g1.div_guard);
    CHECK_I32(g1.rt_q16, 0);
    CHECK_I32(g1.factor_q16, hp::HP_Q16_ONE);
    CHECK_U32(g1.corrected_total, 5U);

    const auto g2 = hp::hp_compute_dead_time_correction(5U, 0U, 0x80000000U);
    CHECK(g2.div_guard);
    CHECK_I32(g2.rt_q16, 0);
    CHECK_I32(g2.factor_q16, hp::HP_Q16_ONE);
    CHECK_U32(g2.corrected_total, 5U);

    std::printf("[PASS] test_dead_time_correction_boundaries\n");
}

void test_q16_saturation_and_rounding() {
    bool sat = false;
    bool div_guard = false;

    // Add saturation.
    CHECK_I32(hp::hp_q16_add_sat(INT32_MAX, 1, &sat), INT32_MAX);
    CHECK(sat);
    sat = false;
    CHECK_I32(hp::hp_q16_add_sat(INT32_MIN, -1, &sat), INT32_MIN);
    CHECK(sat);
    sat = false;
    CHECK_I32(hp::hp_q16_add_sat(100, -40, &sat), 60);
    CHECK(!sat);

    // Sub saturation.
    CHECK_I32(hp::hp_q16_sub_sat(INT32_MIN, 1, &sat), INT32_MIN);
    CHECK(sat);
    sat = false;
    CHECK_I32(hp::hp_q16_sub_sat(INT32_MAX, -1, &sat), INT32_MAX);
    CHECK(sat);

    // Multiply saturation & rounding half away from zero.
    sat = false;
    CHECK_I32(hp::hp_q16_mul_sat(hp::HP_Q16_ONE * 1000, hp::HP_Q16_ONE * 1000, &sat), INT32_MAX);
    CHECK(sat);
    sat = false;
    CHECK_I32(hp::hp_q16_mul_sat(-hp::HP_Q16_ONE * 1000, hp::HP_Q16_ONE * 1000, &sat), INT32_MIN);
    CHECK(sat);
    sat = false;
    // INT32_MIN * -1.0 = +32768.0 -> overflows to INT32_MAX.
    CHECK_I32(hp::hp_q16_mul_sat(INT32_MIN, -hp::HP_Q16_ONE, &sat), INT32_MAX);
    CHECK(sat);
    sat = false;
    // INT32_MIN * +1.0 = exact INT32_MIN (no saturation per Sec. 3.2.3).
    CHECK_I32(hp::hp_q16_mul_sat(INT32_MIN, hp::HP_Q16_ONE, &sat), INT32_MIN);
    CHECK(!sat);
    // Half-LSB rounding: 0.5 LSB * 1.0 -> rounds away from zero.
    sat = false;
    CHECK_I32(hp::hp_q16_mul_sat(1, hp::HP_Q16_HALF, &sat), 1);
    CHECK_I32(hp::hp_q16_mul_sat(-1, hp::HP_Q16_HALF, &sat), -1);
    CHECK(!sat);

    // Reciprocal divide guard.
    CHECK_I32(hp::hp_q16_div_recip_sat(hp::HP_Q16_ONE, 0, &sat, &div_guard), 0);
    CHECK(div_guard);
    div_guard = false;
    CHECK_I32(hp::hp_q16_div_recip_sat(hp::HP_Q16_ONE * 8, hp::HP_Q16_HALF, &sat, &div_guard),
              hp::HP_Q16_ONE * 4);
    CHECK(!div_guard);

    // 64-by-32 restoring division and mean rounding.
    CHECK_U64(hp::hp_u64_div_u32(0x123456789ABCDEF0ULL, 12345U),
              106259090114523ULL);
    CHECK_I32(hp::hp_q16_mean_round_sat(0, 0U, &sat, &div_guard), 0);
    CHECK(div_guard);
    div_guard = false;
    CHECK_I32(hp::hp_q16_mean_round_sat(3, 2U, &sat, &div_guard), 2);
    CHECK_I32(hp::hp_q16_mean_round_sat(-3, 2U, &sat, &div_guard), -2);
    CHECK(!div_guard);
    CHECK_I32(hp::hp_q16_mean_round_sat(static_cast<int64_t>(INT32_MAX) * 3, 2U, &sat, &div_guard),
              INT32_MAX);
    CHECK(sat);

    std::printf("[PASS] test_q16_saturation_and_rounding\n");
}

void test_histogram_boundaries() {
    CHECK_U32(hp::hp_hist_bin_index(-100), 0U);
    CHECK_U32(hp::hp_hist_bin_index(0), 0U);
    CHECK_U32(hp::hp_hist_bin_index(0x000FFFFF), 0U);   // 16.0 fL - 1 LSB
    CHECK_U32(hp::hp_hist_bin_index(0x00100000), 1U);   // 16.0 fL
    CHECK_U32(hp::hp_hist_bin_index(0x00200000), 2U);   // 32.0 fL
    CHECK_U32(hp::hp_hist_bin_index(0x00500000), 5U);   // 80.0 fL
    CHECK_U32(hp::hp_hist_bin_index(0x00A00000), 10U);  // 160.0 fL
    CHECK_U32(hp::hp_hist_bin_index(0x01EFFFFF), 30U);  // 496.0 fL - 1 LSB
    CHECK_U32(hp::hp_hist_bin_index(0x01F00000), 31U);  // 496.0 fL
    CHECK_U32(hp::hp_hist_bin_index(0x02000000), 31U);  // 512.0 fL (clamped)
    CHECK_U32(hp::hp_hist_bin_index(INT32_MAX), 31U);   // max Q16.16 (clamped)

    std::printf("[PASS] test_histogram_boundaries\n");
}

void test_precedence_and_flags() {
    hp::HemoPulseModel model;

    // Input saturation flag overrides coincidence hint.
    auto r = model.classify_event({0U, 100U, 0x005A0000, 0x00050000, 12U,
                                   hp::HP_EVT_FLAG_SAT_CH_A | hp::HP_EVT_FLAG_COINC_HINT});
    CHECK_U8(r.class_code, hp::HP_CLASS_ARTIFACT);
    CHECK_U16(r.flags, hp::HP_FLAG_SATURATED);

    // Invalid width (0, 1, 101) vs valid width (2, 100).
    r = model.classify_event({1U, 200U, 0x005A0000, 0x00050000, 1U, 0U});
    CHECK_U8(r.class_code, hp::HP_CLASS_ARTIFACT);
    CHECK_U16(r.flags, hp::HP_FLAG_INVALID_WIDTH);

    r = model.classify_event({2U, 300U, 0x005A0000, 0x00050000, 101U, 0U});
    CHECK_U8(r.class_code, hp::HP_CLASS_ARTIFACT);
    CHECK_U16(r.flags, hp::HP_FLAG_INVALID_WIDTH);

    r = model.classify_event({3U, 400U, 0x005A0000, 0x00050000, 2U, 0U});
    CHECK_U8(r.class_code, hp::HP_CLASS_RBC);
    CHECK_U16(r.flags, hp::HP_FLAG_NONE);

    // Negative channel -> ARTIFACT without SATURATED or INVALID_WIDTH.
    r = model.classify_event({4U, 500U, -1, 0x00050000, 12U, 0U});
    CHECK_U8(r.class_code, hp::HP_CLASS_ARTIFACT);
    CHECK_U16(r.flags, hp::HP_FLAG_NONE);

    // Optical saturation > 1000.0 -> ARTIFACT + SATURATED.
    r = model.classify_event({5U, 600U, 0x005A0000, hp::HP_OPT_MAX_Q16 + 1, 12U, 0U});
    CHECK_U8(r.class_code, hp::HP_CLASS_ARTIFACT);
    CHECK_U16(r.flags, hp::HP_FLAG_SATURATED);

    // Coincidence hint with ring overflow pending and seq gap.
    model.notify_ring_overflow();
    r = model.classify_event({8U, 700U, 0x005A0000, 0x00050000, 12U, hp::HP_EVT_FLAG_COINC_HINT});
    CHECK_U8(r.class_code, hp::HP_CLASS_COINCIDENCE);
    CHECK_U16(r.flags, static_cast<uint16_t>(hp::HP_FLAG_SEQ_GAP |
                                             hp::HP_FLAG_RING_OVERFLOW |
                                             hp::HP_FLAG_COINCIDENCE));

    // Ring overflow flag clears after one record.
    r = model.classify_event({9U, 800U, 0x001E0000, 0x00050000, 12U, 0U});  // 30.0 fL gap -> UNKNOWN
    CHECK_U8(r.class_code, hp::HP_CLASS_UNKNOWN);
    CHECK_U16(r.flags, hp::HP_FLAG_NONE);

    // PLT volume with high optical scatter (> 10.0) -> UNKNOWN.
    r = model.classify_event({10U, 900U, 0x000A0000, hp::HP_OPT_PLT_MAX_Q16 + 1, 12U, 0U});
    CHECK_U8(r.class_code, hp::HP_CLASS_UNKNOWN);
    CHECK_U16(r.flags, hp::HP_FLAG_NONE);

    // Empty window frame checks.
    model.reset();
    const auto empty = model.build_telemetry_frame(7U, 0U, 0U);
    CHECK(model.div_guard_latched());
    CHECK_U32(empty.frame_seq, 7U);
    CHECK_U32(empty.window_start_us, 0U);
    CHECK_U32(empty.window_end_us, 0U);
    CHECK_U32(empty.raw_total, 0U);
    CHECK_U32(empty.corrected_total, 0U);
    CHECK_I32(empty.mean_metric_q16, 0);
    CHECK_I32(empty.index_q16, hp::HP_Q16_ONE);
    uint8_t wire[hp::HP_FRAME_SIZE]{};
    hp::hp_serialize_telemetry_frame(empty, wire);
    CHECK_U32(hp::hp_crc32_ieee(wire, hp::HP_FRAME_CRC_OFFSET), empty.crc32);

    std::printf("[PASS] test_precedence_and_flags\n");
}

}  // namespace

int main() {
    test_crc32_standard();
    test_smoke_burst();
    test_timestamp_wraparound_and_coincidence_gaps();
    test_dead_time_correction_boundaries();
    test_q16_saturation_and_rounding();
    test_histogram_boundaries();
    test_precedence_and_flags();

    if (g_failures != 0) {
        std::printf("FAILED: %d assertion(s) failed\n", g_failures);
        return 1;
    }
    std::printf("ALL MODEL TESTS PASS\n");
    return 0;
}
