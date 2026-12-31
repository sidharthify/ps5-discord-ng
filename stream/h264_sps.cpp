#include "h264_sps.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>

#define LEVEL_FULL_HD   42
#define LEVEL_MAX_MBS   8704  /* macroblocks in a picture */
#define LEVEL_DPB_MBS   34816 /* macroblocks in all reference frames */
#define MAX_REFS        16
#define EXTENDED_SAR    255

namespace {

/* Reads bits, and remembers running past the end. */
struct bit_reader {
    const std::string &data;
    size_t at = 0;
    bool ok = true;

    explicit bit_reader(const std::string &d) : data(d) {}

    unsigned bit() {
        if (at >= data.size() * 8) {
            ok = false;
            return 0;
        }
        unsigned b = (uint8_t)data[at / 8] >> (7 - at % 8) & 1;
        at++;
        return b;
    }
    uint32_t bits(int n) {
        uint32_t v = 0;
        while (n-- > 0) v = v << 1 | bit();
        return v;
    }
    uint32_t ue() {
        int zeros = 0;
        while (ok && zeros < 32 && !bit()) zeros++;
        if (zeros >= 32) ok = false;
        return ok ? (1u << zeros) - 1 + bits(zeros) : 0;
    }
    int32_t se() {
        uint32_t v = ue();
        return v & 1 ? (int32_t)(v / 2 + 1) : -(int32_t)(v / 2);
    }
};

struct bit_writer {
    std::string data;
    int used = 0; /* bits in the last byte */

    void bit(unsigned b) {
        if (used == 0) data += '\0';
        if (b) data.back() = (char)((uint8_t)data.back() | 0x80 >> used);
        used = (used + 1) % 8;
    }
    void ue(uint32_t v) {
        int length = 0;
        while ((v + 1) >> (length + 1)) length++;
        for (int i = 0; i < length; i++) bit(0);
        for (int i = length; i >= 0; i--) bit((v + 1) >> i & 1);
    }
    void copy(const std::string &from, size_t begin, size_t end) {
        bit_reader r(from);
        for (r.at = begin; r.at < end;) bit(r.bit());
    }
};

void skip_scaling_lists(bit_reader &r, int lists) {
    for (int i = 0; i < lists && r.ok; i++) {
        if (!r.bit()) continue;
        int last = 8, next = 8;
        for (int j = 0; j < (i < 6 ? 16 : 64) && r.ok; j++) {
            if (next) next = (last + r.se() + 256) % 256;
            if (next) last = next;
        }
    }
}

void skip_hrd(bit_reader &r) {
    uint32_t count = r.ue() + 1;
    r.bits(8);
    for (uint32_t i = 0; i < count && r.ok; i++) {
        r.ue();
        r.ue();
        r.bit();
    }
    r.bits(20);
}

std::string without_escapes(const std::string &nal) {
    std::string out;
    int zeros = 0;
    for (char c : nal) {
        if (zeros >= 2 && c == 3) {
            zeros = 0;
            continue;
        }
        out += c;
        zeros = c == 0 ? zeros + 1 : 0;
    }
    return out;
}

std::string with_escapes(const std::string &raw) {
    std::string out;
    int zeros = 0;
    for (char c : raw) {
        if (zeros >= 2 && (uint8_t)c <= 3) {
            out += '\3';
            zeros = 0;
        }
        out += c;
        zeros = c == 0 ? zeros + 1 : 0;
    }
    return out;
}

} // namespace

bool sps_fit_full_hd(std::string &nal, sps_info *info) {
    std::string raw = without_escapes(nal);
    bit_reader r(raw);
    r.bits(8);
    uint32_t profile = r.bits(8);
    r.bits(16);
    r.ue();
    if (profile == 100 || profile == 110 || profile == 122 || profile == 244 || profile == 44 || profile == 83 ||
        profile == 86 || profile == 118 || profile == 128) {
        uint32_t chroma = r.ue();
        if (chroma == 3) r.bit();
        r.ue();
        r.ue();
        r.bit();
        if (r.bit()) skip_scaling_lists(r, chroma == 3 ? 12 : 8);
    }
    r.ue();
    uint32_t order = r.ue();
    if (order == 0) {
        r.ue();
    } else if (order == 1) {
        r.bit();
        r.se();
        r.se();
        uint32_t count = r.ue();
        for (uint32_t i = 0; i < count && r.ok; i++) r.se();
    }
    size_t refs_begin = r.at;
    uint32_t refs = r.ue();
    size_t refs_end = r.at;
    r.bit();
    uint32_t width = r.ue() + 1, height = r.ue() + 1;
    if (!r.bit()) {
        height *= 2;
        r.bit();
    }
    r.bit();
    if (r.bit()) {
        for (int i = 0; i < 4; i++) r.ue();
    }

    /* The VUI may repeat how many frames the decoder has to keep. */
    size_t kept_begin = 0, kept_end = 0;
    uint32_t reorder = 0, kept = 0;
    if (r.bit()) {
        if (r.bit() && r.bits(8) == EXTENDED_SAR) r.bits(32);
        if (r.bit()) r.bit();
        if (r.bit()) {
            r.bits(4);
            if (r.bit()) r.bits(24);
        }
        if (r.bit()) {
            r.ue();
            r.ue();
        }
        if (r.bit()) {
            r.bits(32);
            r.bits(32);
            r.bit();
        }
        bool nal_hrd = r.bit();
        if (nal_hrd) skip_hrd(r);
        bool vcl_hrd = r.bit();
        if (vcl_hrd) skip_hrd(r);
        if (nal_hrd || vcl_hrd) r.bit();
        r.bit();
        if (r.bit()) {
            r.bit();
            for (int i = 0; i < 4; i++) r.ue();
            reorder = r.ue();
            kept_begin = r.at;
            kept = r.ue();
            kept_end = r.at;
        }
    }
    if (!r.ok || refs > MAX_REFS || width > 1024 || height > 1024) return false;

    uint32_t mbs = width * height, most = mbs <= LEVEL_MAX_MBS ? std::min<uint32_t>(LEVEL_DPB_MBS / mbs, MAX_REFS) : MAX_REFS;
    if (info) {
        info->width = width * 16;
        info->height = height * 16;
        info->refs = refs;
        info->refs_kept = std::min(refs, most);
    }
    if ((uint8_t)raw[3] > LEVEL_FULL_HD) raw[3] = LEVEL_FULL_HD;
    if (refs > most || kept > most) {
        bit_writer w;
        w.copy(raw, 0, refs_begin);
        w.ue(std::min(refs, most));
        size_t end = refs_end;
        if (kept_end) {
            w.copy(raw, refs_end, kept_begin);
            w.ue(std::max(std::min(kept, most), reorder));
            end = kept_end;
        }
        w.copy(raw, end, r.at);
        w.bit(1);
        raw = w.data;
    }
    nal = with_escapes(raw);
    return true;
}
