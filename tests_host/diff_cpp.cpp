#include <cstdint>
#include <cstdio>
#include <cstring>
#include <type_traits>

#include "hp_model.hpp"

static_assert(std::is_trivially_copyable_v<hp::hp_pulse_event_t>, "evt trivially copyable");
static_assert(sizeof(hp::hp_pulse_event_t) == 20U, "hp_pulse_event_t size");
static_assert(sizeof(hp::hp_class_record_t) == 16U, "hp_class_record_t size");
static_assert(hp::HP_FRAME_SIZE == 204U, "hp_telemetry_frame_t size");

static bool read_exact(std::FILE* fp, void* buf, std::size_t n) {
    return std::fread(buf, 1U, n, fp) == n;
}

static uint32_t read_u32_le(const uint8_t b[4]) {
    return static_cast<uint32_t>(b[0]) |
           (static_cast<uint32_t>(b[1]) << 8U) |
           (static_cast<uint32_t>(b[2]) << 16U) |
           (static_cast<uint32_t>(b[3]) << 24U);
}

int main(int argc, char** argv) {
    if (argc != 3) {
        std::fprintf(stderr, "usage: %s <input.bin> <output.bin>\n", argv[0]);
        return 2;
    }

    std::FILE* fin = std::fopen(argv[1], "rb");
    std::FILE* fout = std::fopen(argv[2], "wb");
    if ((fin == nullptr) || (fout == nullptr)) {
        if (fin != nullptr) { std::fclose(fin); }
        if (fout != nullptr) { std::fclose(fout); }
        std::fprintf(stderr, "failed to open input/output file\n");
        return 2;
    }

    uint8_t hdr4[4];
    if (!read_exact(fin, hdr4, 4U)) {
        std::fclose(fin);
        std::fclose(fout);
        std::fprintf(stderr, "missing case count\n");
        return 2;
    }
    const uint32_t num_cases = read_u32_le(hdr4);

    hp::HemoPulseModel model;
    model.reset();

    for (uint32_t c = 0U; c < num_cases; ++c) {
        uint8_t case_hdr[17];
        if (!read_exact(fin, case_hdr, sizeof(case_hdr))) {
            std::fclose(fin);
            std::fclose(fout);
            std::fprintf(stderr, "truncated case header at %u\n", c);
            return 2;
        }
        const uint8_t mode = case_hdr[0];
        const uint32_t n_events = read_u32_le(case_hdr + 1U);
        const uint32_t frame_seq = read_u32_le(case_hdr + 5U);
        const uint32_t drop_count = read_u32_le(case_hdr + 9U);
        const uint32_t ring_ovf_count = read_u32_le(case_hdr + 13U);

        if (mode == 0U) {
            model.reset();
        } else {
            model.reset_window();
        }

        for (uint32_t i = 0U; i < n_events; ++i) {
            uint8_t evt_pkt[21];
            if (!read_exact(fin, evt_pkt, sizeof(evt_pkt))) {
                std::fclose(fin);
                std::fclose(fout);
                std::fprintf(stderr, "truncated event at case %u idx %u\n", c, i);
                return 2;
            }
            if (evt_pkt[0] != 0U) {
                model.notify_ring_overflow();
            }
            hp::hp_pulse_event_t evt{};
            std::memcpy(&evt, evt_pkt + 1U, sizeof(evt));

            const hp::hp_class_record_t rec = model.classify_event(evt);
            uint8_t rec_bytes[16];
            std::memset(rec_bytes, 0, sizeof(rec_bytes));
            std::memcpy(rec_bytes, &rec, sizeof(rec));
            if (std::fwrite(rec_bytes, 1U, sizeof(rec_bytes), fout) != sizeof(rec_bytes)) {
                std::fclose(fin);
                std::fclose(fout);
                return 2;
            }
        }

        const hp::hp_telemetry_frame_t frame =
            model.build_telemetry_frame(frame_seq, drop_count, ring_ovf_count);
        uint8_t frame_bytes[hp::HP_FRAME_SIZE];
        hp::hp_serialize_telemetry_frame(frame, frame_bytes);

        if (std::fwrite(frame_bytes, 1U, sizeof(frame_bytes), fout) != sizeof(frame_bytes)) {
            std::fclose(fin);
            std::fclose(fout);
            return 2;
        }
    }

    std::fclose(fin);
    if (std::fclose(fout) != 0) {
        return 2;
    }
    return 0;
}
