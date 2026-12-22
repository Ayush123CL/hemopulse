import random
import struct
import subprocess
import sys

Q16 = 65536
I32_MIN = -0x80000000
I32_MAX = 0x7FFFFFFF
U32_MAX = 0xFFFFFFFF

FRAME_FIELDS = [
    ("magic", 0, "<I"),
    ("version", 4, "<H"),
    ("payload_len", 6, "<H"),
    ("frame_seq", 8, "<I"),
    ("window_start_us", 12, "<I"),
    ("window_end_us", 16, "<I"),
] + [(f"class_counts[{i}]", 20 + 4 * i, "<I") for i in range(7)] + [
    ("raw_total", 48, "<I"),
    ("corrected_total", 52, "<I"),
    ("drop_count", 56, "<I"),
    ("overflow_count", 60, "<I"),
] + [(f"hist_bins[{i}]", 64 + 4 * i, "<I") for i in range(32)] + [
    ("mean_metric_q16", 192, "<i"),
    ("index_q16", 196, "<i"),
    ("crc32", 200, "<I"),
]


def evt(seq, ts, ch_a, ch_b, width=12, flags=0, ovf=0):
    ch_a = max(I32_MIN, min(I32_MAX, ch_a))
    ch_b = max(I32_MIN, min(I32_MAX, ch_b))
    return (ovf & 1, seq & U32_MAX, ts & U32_MAX, ch_a, ch_b, width & 0xFFFF, flags & 0xFFFF)


def build_cases():
    cases = []

    cases.append(("empty_window", 0, 0, 0, 0, []))
    cases.append(("single_event_div_guard", 0, 1, 0, 0, [
        evt(0, 100, 90 * Q16, 5 * Q16),
    ]))
    cases.append(("gaps_14_15_16_and_wraparound", 0, 2, 0, 0, [
        evt(0xFFFFFFFE, 0xFFFFFFF0, 10 * Q16, 2 * Q16),
        evt(0xFFFFFFFF, 0xFFFFFFFE, 10 * Q16, 2 * Q16),  # +14 us
        evt(0x00000000, 0x0000000D, 10 * Q16, 2 * Q16),  # +15 us
        evt(0x00000001, 0x0000001D, 10 * Q16, 2 * Q16),  # +16 us
        evt(0x00000002, 0x0000001D, 10 * Q16, 2 * Q16),  # +0 us
        evt(0x00000004, 0x8000001C, 90 * Q16, 5 * Q16),  # seq gap + delta=0x7FFFFFFF
        evt(0x00000005, 0x8000001B, 90 * Q16, 5 * Q16),  # time reversal
    ]))
    cases.append(("window_us_half_range_guard", 0, 3, 0, 0, [
        evt(0, 0x00000000, 90 * Q16, 5 * Q16),
        evt(1, 0x80000000, 90 * Q16, 5 * Q16),
    ]))
    cases.append(("window_us_wrap_valid", 0, 4, 0, 0, [
        evt(0, 0xFFFFFF00, 90 * Q16, 5 * Q16),
        evt(1, 0x00000AB8, 90 * Q16, 5 * Q16),  # window_us = 3000
    ]))

    # Dead-time r*tau boundaries: 100 * 15 / 3000 == 0.50
    for label, win_us in [("rt_just_below_0_50", 3001), ("rt_exact_0_50", 3000),
                          ("rt_just_above_0_50", 2999), ("rt_high_above_0_50", 1000)]:
        evts = [evt(i, (i * win_us) // 99, 90 * Q16, 5 * Q16) for i in range(100)]
        cases.append((label, 0, 5, 0, 0, evts))

    # Exhaustive class & optical boundary sweep
    ch_a_vals = [I32_MIN, -Q16, -1, 0, 1]
    for fL in [2, 20, 36, 160, 450, 496, 512]:
        ch_a_vals.extend([fL * Q16 - 1, fL * Q16, fL * Q16 + 1])
    ch_a_vals.append(I32_MAX)
    ch_b_vals = [-1, 0, 10 * Q16 - 1, 10 * Q16, 10 * Q16 + 1, I32_MAX]
    b_evts = []
    idx = 0
    for a in ch_a_vals:
        for b in ch_b_vals:
            b_evts.append(evt(idx, idx * 20, a, b))
            idx += 1
    cases.append(("class_and_optical_boundaries", 0, 6, 0, 0, b_evts))

    # Histogram bin edges (0..512+ fL at 16 fL/bin)
    h_evts = []
    idx = 0
    for k in range(34):
        for off in (-1, 0, 1):
            h_evts.append(evt(idx, idx * 20, k * 16 * Q16 + off, 0))
            idx += 1
    cases.append(("hist_bin_boundaries", 0, 7, 0, 0, h_evts))

    # Flags, precedence, and ring overflow pending
    f_evts = []
    for idx, fl in enumerate([0x0000, 0x0001, 0x0002, 0x0004, 0x0008, 0x0010,
                              0x0020, 0x0040, 0x0080, 0x8000, 0xFFFF]):
        f_evts.append(evt(idx * 2, idx * 14, 1 * Q16 if idx % 2 else 90 * Q16,
                          15 * Q16 if idx % 3 == 0 else 5 * Q16, width=10 + idx,
                          flags=fl, ovf=1 if idx in (0, 5, 10) else 0))
    cases.append(("flags_and_precedence", 0, 8, 12, 3, f_evts))

    # Mean rounding half-away-from-zero ties and extreme clamps
    cases.append(("mean_pos_tie", 0, 9, 0, 0, [
        evt(0, 100, 3, 0),
        evt(1, 200, 0, 0),
    ]))
    cases.append(("mean_neg_tie", 0, 10, 0, 0, [
        evt(0, 100, -3, 0),
        evt(1, 200, 0, 0),
    ]))
    cases.append(("mean_extreme_neg", 0, 11, 0, 0, [
        evt(0, 100, I32_MIN, 0),
        evt(1, 200, I32_MIN, 0),
        evt(2, 300, I32_MIN, 0),
    ]))
    cases.append(("mean_extreme_pos", 0, 12, 0, 0, [
        evt(0, 100, I32_MAX, 0),
        evt(1, 200, I32_MAX, 0),
    ]))
    cases.append(("counter_saturation_params", 0, U32_MAX, U32_MAX, U32_MAX, [
        evt(0, 100, 90 * Q16, 5 * Q16, ovf=1),
    ]))

    # Multi-window streaming (mode=1 calls reset_window without full init)
    cases.append(("stream_win0", 0, 100, 1, 2, [
        evt(0xFFFFFFFE, 0xFFFFFFF8, 90 * Q16, 5 * Q16),
        evt(0xFFFFFFFF, 0x00000005, 10 * Q16, 2 * Q16, ovf=1),  # wrap + 13 us
    ]))
    cases.append(("stream_win1", 1, 101, 2, 0, [
        evt(0x00000000, 0x00000014, 200 * Q16, 1 * Q16),  # seq wrap + 15 us from prev window
        evt(0x00000001, 0x00000024, 500 * Q16, 5 * Q16),  # +16 us
    ]))
    cases.append(("stream_win2_empty", 1, 102, 2, 0, []))
    cases.append(("stream_win3_after_empty", 1, 103, 3, 1, [
        evt(0x00000003, 0x00000020, 90 * Q16, 12 * Q16),  # seq gap + reversal across empty window
    ]))

    # Deterministic randomized fuzz (500 windows, mixed mode=0 and mode=1)
    rng = random.Random(20261222)
    cur_seq = 0
    cur_ts = 0
    for f in range(500):
        mode = 0 if (f == 0 or rng.random() < 0.5) else 1
        if mode == 0:
            cur_seq = rng.choice([0, 0xFFFFFFF0, rng.randint(0, U32_MAX)])
            cur_ts = rng.choice([0, 100, 0xFFFFFF00, rng.randint(0, U32_MAX)])
        n = rng.randint(0, 64)
        evts = []
        for _ in range(n):
            seq_delta = rng.choices([1, 0, 2, 100], weights=[80, 5, 10, 5])[0]
            ts_delta = rng.choices(
                [0, 14, 15, 16, rng.randint(1, 500), -rng.randint(1, 50), 0x80000000],
                weights=[5, 12, 12, 12, 49, 7, 3],
            )[0]
            cur_seq = (cur_seq + seq_delta) & U32_MAX
            cur_ts = (cur_ts + ts_delta) & U32_MAX
            a_choice = rng.random()
            if a_choice < 0.15:
                ch_a = rng.choice([I32_MIN, -1, 0, 2*Q16, 20*Q16, 36*Q16, 160*Q16,
                                   450*Q16, 496*Q16, 512*Q16, I32_MAX]) + rng.randint(-2, 2)
            elif a_choice < 0.30:
                ch_a = rng.randint(I32_MIN, I32_MAX)
            else:
                ch_a = rng.randint(-5 * Q16, 550 * Q16)
            b_choice = rng.random()
            if b_choice < 0.25:
                ch_b = rng.choice([-1, 0, 10 * Q16 - 1, 10 * Q16, 10 * Q16 + 1, I32_MAX])
            else:
                ch_b = rng.randint(-Q16, 30 * Q16)
            flags = rng.choice([0, 0, 0, 0x0001, 0x0002, 0x0004, 0x0008, 0x0010,
                                0x0020, 0x0040, 0x0080, rng.randint(0, 0xFFFF)])
            ovf = 1 if rng.random() < 0.08 else 0
            evts.append(evt(cur_seq, cur_ts, ch_a, ch_b, width=rng.randint(0, 200),
                            flags=flags, ovf=ovf))
        drop = rng.choice([0, rng.randint(0, 50), U32_MAX]) if rng.random() < 0.3 else 0
        rovf = rng.choice([0, rng.randint(0, 20), U32_MAX]) if rng.random() < 0.3 else 0
        cases.append((f"fuzz_{f:03d}", mode, f, drop, rovf, evts))

    return cases


def decode_frame_diffs(c_f, cpp_f):
    diffs = []
    for name, off, fmt in FRAME_FIELDS:
        cv = struct.unpack_from(fmt, c_f, off)[0]
        pv = struct.unpack_from(fmt, cpp_f, off)[0]
        if cv != pv:
            diffs.append(f"  {name}@{off}: C={cv} (0x{cv & U32_MAX:X}) vs C++={pv} (0x{pv & U32_MAX:X})")
    return diffs


def main():
    cases = build_cases()
    in_path = "build/diff_in.bin"
    c_path = "build/diff_out_c.bin"
    cpp_path = "build/diff_out_cpp.bin"

    total_events = 0
    with open(in_path, "wb") as fp:
        fp.write(struct.pack("<I", len(cases)))
        for _, mode, frame_seq, drop, rovf, evts in cases:
            fp.write(struct.pack("<BIIII", mode, len(evts), frame_seq, drop, rovf))
            for e in evts:
                fp.write(struct.pack("<BIIiiHH", *e))
            total_events += len(evts)

    subprocess.run(["./build/diff_c", in_path, c_path], check=True)
    subprocess.run(["./build/diff_cpp", in_path, cpp_path], check=True)

    c_data = open(c_path, "rb").read()
    cpp_data = open(cpp_path, "rb").read()
    expected_len = total_events * 16 + len(cases) * 204
    if len(c_data) != expected_len or len(cpp_data) != expected_len:
        print(f"SIZE MISMATCH: c={len(c_data)} cpp={len(cpp_data)} exp={expected_len}")
        return 1

    off = 0
    mismatches = 0
    for name, mode, frame_seq, drop, rovf, evts in cases:
        for i in range(len(evts)):
            cr = c_data[off:off + 16]
            pr = cpp_data[off:off + 16]
            if cr != pr:
                mismatches += 1
                if mismatches <= 10:
                    print(f"[EVENT MISMATCH] case={name} mode={mode} idx={i} input={evts[i]}")
                    print(f"  C  : {cr.hex()}")
                    print(f"  C++: {pr.hex()}")
            off += 16
        cf = c_data[off:off + 204]
        pf = cpp_data[off:off + 204]
        if cf != pf:
            mismatches += 1
            if mismatches <= 10:
                print(f"[FRAME MISMATCH] case={name} mode={mode} n={len(evts)} fseq={frame_seq} drop={drop} rovf={rovf}")
                for line in decode_frame_diffs(cf, pf):
                    print(line)
        off += 204

    if mismatches == 0:
        print(f"DIFF PASS: {len(cases)} cases, {total_events} events, {expected_len} bytes compared — 0 mismatches")
        return 0
    print(f"DIFF FAIL: {mismatches} mismatches across {len(cases)} cases ({total_events} events)")
    return 1


if __name__ == "__main__":
    sys.exit(main())
