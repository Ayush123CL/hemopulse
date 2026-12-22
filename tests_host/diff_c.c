#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "hp_classify.h"
#include "hp_crc32.h"

_Static_assert(sizeof(hp_pulse_event_t) == 20U, "hp_pulse_event_t size");
_Static_assert(sizeof(hp_class_record_t) == 16U, "hp_class_record_t size");
_Static_assert(sizeof(hp_telemetry_frame_t) == 204U, "hp_telemetry_frame_t size");

static int read_exact(FILE *fp, void *buf, size_t n) {
    return fread(buf, 1U, n, fp) == n;
}

static uint32_t read_u32_le(const uint8_t b[4]) {
    return ((uint32_t)b[0]) |
           ((uint32_t)b[1] << 8U) |
           ((uint32_t)b[2] << 16U) |
           ((uint32_t)b[3] << 24U);
}

int main(int argc, char **argv) {
    if (argc != 3) {
        fprintf(stderr, "usage: %s <input.bin> <output.bin>\n", argv[0]);
        return 2;
    }

    FILE *fin = fopen(argv[1], "rb");
    FILE *fout = fopen(argv[2], "wb");
    if ((fin == NULL) || (fout == NULL)) {
        if (fin != NULL) { fclose(fin); }
        if (fout != NULL) { fclose(fout); }
        fprintf(stderr, "failed to open input/output file\n");
        return 2;
    }

    uint8_t hdr4[4];
    if (!read_exact(fin, hdr4, 4U)) {
        fclose(fin);
        fclose(fout);
        fprintf(stderr, "missing case count\n");
        return 2;
    }
    const uint32_t num_cases = read_u32_le(hdr4);

    hp_classify_state_t st;
    hp_classify_init(&st);

    for (uint32_t c = 0U; c < num_cases; c++) {
        uint8_t case_hdr[17];
        if (!read_exact(fin, case_hdr, sizeof(case_hdr))) {
            fclose(fin);
            fclose(fout);
            fprintf(stderr, "truncated case header at %u\n", c);
            return 2;
        }
        const uint8_t mode = case_hdr[0];
        const uint32_t n_events = read_u32_le(case_hdr + 1U);
        const uint32_t frame_seq = read_u32_le(case_hdr + 5U);
        const uint32_t drop_count = read_u32_le(case_hdr + 9U);
        const uint32_t ring_ovf_count = read_u32_le(case_hdr + 13U);

        if (mode == 0U) {
            hp_classify_init(&st);
        } else {
            hp_classify_reset_window(&st);
        }

        for (uint32_t i = 0U; i < n_events; i++) {
            uint8_t evt_pkt[21];
            if (!read_exact(fin, evt_pkt, sizeof(evt_pkt))) {
                fclose(fin);
                fclose(fout);
                fprintf(stderr, "truncated event at case %u idx %u\n", c, i);
                return 2;
            }
            const uint8_t ovf_pending = evt_pkt[0];
            hp_pulse_event_t evt;
            memcpy(&evt, evt_pkt + 1U, sizeof(evt));

            hp_class_record_t rec;
            memset(&rec, 0, sizeof(rec));
            hp_classify_event(&st, &evt, ovf_pending, &rec);

            if (fwrite(&rec, 1U, sizeof(rec), fout) != sizeof(rec)) {
                fclose(fin);
                fclose(fout);
                return 2;
            }
        }

        hp_telemetry_frame_t frame;
        memset(&frame, 0, sizeof(frame));
        hp_classify_build_telemetry(&st, frame_seq, drop_count, ring_ovf_count, &frame);

        if (fwrite(&frame, 1U, sizeof(frame), fout) != sizeof(frame)) {
            fclose(fin);
            fclose(fout);
            return 2;
        }
    }

    fclose(fin);
    if (fclose(fout) != 0) {
        return 2;
    }
    return 0;
}
