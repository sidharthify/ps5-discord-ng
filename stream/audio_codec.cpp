#include "audio_codec.h"

#define DR_MP3_IMPLEMENTATION
#define DR_WAV_IMPLEMENTATION
#define DR_FLAC_IMPLEMENTATION
#include <dr_flac.h>
#include <dr_mp3.h>
#include <dr_wav.h>
#include <opus/opus.h>

#include <algorithm>
#include <cmath>
#include <cstring>

#define OPUS_RATE       48000
#define OPUS_MAX_FRAMES 5760 /* 120 ms, the longest Opus packet */
#define VOICE_BITRATE   32000
#define FRAMES_PER_SEC  50
#define MAX_BARS        256
#define PAGE_FIRST      2
#define PAGE_LAST       4

static uint32_t le32(const uint8_t *p) {
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

struct ogg_stream {
    std::vector<std::vector<uint8_t>> packets;
    uint64_t last_granule = 0;
};

static ogg_stream read_ogg(const uint8_t *data, size_t len) {
    ogg_stream out;
    std::vector<uint8_t> packet;
    size_t pos = 0;
    while (pos + 27 <= len && memcmp(data + pos, "OggS", 4) == 0) {
        const uint8_t *page = data + pos;
        size_t segments = page[26], body = pos + 27 + segments;
        if (body > len) break;
        uint64_t granule = le32(page + 6) | (uint64_t)le32(page + 10) << 32;
        if (granule != UINT64_MAX) out.last_granule = granule;
        for (size_t i = 0; i < segments; i++) {
            size_t n = page[27 + i];
            if (body + n > len) return out;
            packet.insert(packet.end(), data + body, data + body + n);
            body += n;
            if (n == 255) continue;
            out.packets.push_back(std::move(packet));
            packet.clear();
        }
        pos = body;
    }
    return out;
}

static audio_source open_opus(const uint8_t *data, size_t len) {
    auto ogg = std::make_shared<ogg_stream>(read_ogg(data, len));
    const auto &packets = ogg->packets;
    if (packets.size() < 3 || packets[0].size() < 19 || memcmp(packets[0].data(), "OpusHead", 8) != 0 || packets[0][18] != 0)
        return {};
    int err = 0;
    std::shared_ptr<OpusDecoder> dec(opus_decoder_create(OPUS_RATE, 2, &err), opus_decoder_destroy);
    if (err != OPUS_OK) return {};

    struct cursor { size_t packet = 2, pos = 0, have = 0, skip; std::vector<int16_t> pcm = std::vector<int16_t>(OPUS_MAX_FRAMES * 2); };
    auto c = std::make_shared<cursor>();
    c->skip = (size_t)packets[0][10] | (size_t)packets[0][11] << 8;
    audio_source src;
    src.rate = OPUS_RATE;
    src.channels = 2;
    if (ogg->last_granule > c->skip) src.duration = (double)(ogg->last_granule - c->skip) / OPUS_RATE;
    src.read = [ogg, dec, c](int16_t *out, size_t frames) -> size_t {
        while (c->pos == c->have) {
            if (c->packet == ogg->packets.size()) return 0;
            const auto &p = ogg->packets[c->packet++];
            int n = opus_decode(dec.get(), p.data(), (opus_int32)p.size(), c->pcm.data(), OPUS_MAX_FRAMES, 0);
            c->have = n > 0 ? (size_t)n : 0;
            c->pos = std::min(c->skip, c->have);
            c->skip -= c->pos;
        }
        size_t n = std::min(frames, c->have - c->pos);
        memcpy(out, &c->pcm[c->pos * 2], n * 2 * sizeof(int16_t));
        c->pos += n;
        return n;
    };
    return src;
}

static audio_source make_source(std::function<size_t(int16_t *, size_t)> read, uint32_t rate, uint32_t channels, uint64_t frames) {
    audio_source src;
    src.read = read;
    src.rate = (int)rate;
    src.channels = (int)channels;
    src.duration = rate ? (double)frames / rate : 0;
    return src;
}

static audio_source open_mp3(const uint8_t *data, size_t len) {
    std::shared_ptr<drmp3> d(new drmp3(), [](drmp3 *p) { drmp3_uninit(p); delete p; });
    if (!drmp3_init_memory(d.get(), data, len, NULL)) return {};
    uint64_t frames = drmp3_get_pcm_frame_count(d.get());
    return make_source([d](int16_t *out, size_t n) { return (size_t)drmp3_read_pcm_frames_s16(d.get(), n, out); },
                       d->sampleRate, d->channels, frames);
}

static audio_source open_wav(const uint8_t *data, size_t len) {
    std::shared_ptr<drwav> d(new drwav(), [](drwav *p) { drwav_uninit(p); delete p; });
    if (!drwav_init_memory(d.get(), data, len, NULL)) return {};
    return make_source([d](int16_t *out, size_t n) { return (size_t)drwav_read_pcm_frames_s16(d.get(), n, out); },
                       d->sampleRate, d->channels, d->totalPCMFrameCount);
}

static audio_source open_flac(const uint8_t *data, size_t len) {
    std::shared_ptr<drflac> d(drflac_open_memory(data, len, NULL), [](drflac *p) { if (p) drflac_close(p); });
    if (!d) return {};
    return make_source([d](int16_t *out, size_t n) { return (size_t)drflac_read_pcm_frames_s16(d.get(), n, out); },
                       d->sampleRate, d->channels, d->totalPCMFrameCount);
}

audio_source audio_open(const uint8_t *data, size_t len) {
    static const struct { const char *magic; audio_source (*open)(const uint8_t *, size_t); } FORMATS[] = {
        {"OggS", open_opus}, {"RIFF", open_wav}, {"fLaC", open_flac},
    };
    audio_source src;
    if (len < 4) return src;
    auto open = open_mp3;
    for (const auto &f : FORMATS) {
        if (memcmp(data, f.magic, 4) == 0) open = f.open;
    }
    src = open(data, len);
    if (src.rate <= 0 || src.channels <= 0) src.read = nullptr;
    return src;
}

audio_converter::audio_converter(const audio_source &source)
    : src(source), block(1024 * (size_t)source.channels), step((double)source.rate / OPUS_RATE) {}

bool audio_converter::next_frame() {
    if (block_pos == block_frames) {
        block_frames = src.read(block.data(), block.size() / (size_t)src.channels);
        block_pos = 0;
        if (block_frames == 0) return false;
    }
    const int16_t *f = &block[block_pos++ * (size_t)src.channels];
    memcpy(prev, cur, sizeof(prev));
    cur[0] = f[0];
    cur[1] = src.channels > 1 ? f[1] : f[0];
    return true;
}

size_t audio_converter::read(int16_t *out, size_t frames) {
    for (size_t i = 0; i < frames; i++) {
        while (offset >= 1.0) {
            if (!next_frame()) return i;
            offset -= 1.0;
        }
        for (int c = 0; c < 2; c++) out[i * 2 + c] = (int16_t)(prev[c] + (cur[c] - prev[c]) * offset);
        offset += step;
    }
    return frames;
}

static void put_le(std::string &s, uint64_t v, int bytes) {
    for (int i = 0; i < bytes; i++) s += (char)(v >> (8 * i));
}

static uint32_t ogg_crc(const std::string &s) {
    uint32_t crc = 0;
    for (unsigned char c : s) {
        crc ^= (uint32_t)c << 24;
        for (int i = 0; i < 8; i++) crc = crc << 1 ^ (crc & 0x80000000u ? 0x04c11db7u : 0);
    }
    return crc;
}

voice_encoder::voice_encoder(int input_rate) : rate(input_rate) {
    int err = 0, lookahead = 0;
    enc = opus_encoder_create(rate, 1, OPUS_APPLICATION_VOIP, &err);
    opus_encoder_ctl(enc, OPUS_SET_BITRATE(VOICE_BITRATE));
    opus_encoder_ctl(enc, OPUS_GET_LOOKAHEAD(&lookahead));
    std::string head = "OpusHead", tags = "OpusTags";
    head += (char)1;
    head += (char)1;
    put_le(head, (uint64_t)(lookahead * (OPUS_RATE / rate)), 2);
    put_le(head, (uint64_t)rate, 4);
    put_le(head, 0, 3);
    put_le(tags, 3, 4);
    tags += "dng";
    put_le(tags, 0, 4);
    write_page(head, PAGE_FIRST);
    write_page(tags, 0);
}

voice_encoder::~voice_encoder() {
    opus_encoder_destroy(enc);
}

/* One packet per page. Packets here are far below the 64 KB page limit. */
void voice_encoder::write_page(const std::string &packet, int flags) {
    std::string page = "OggS";
    page += (char)0;
    page += (char)flags;
    put_le(page, granule, 8);
    put_le(page, 1, 4);
    put_le(page, sequence++, 4);
    put_le(page, 0, 4);
    page += (char)(packet.size() / 255 + 1);
    page.append(packet.size() / 255, (char)255);
    page += (char)(packet.size() % 255);
    page += packet;
    std::string crc;
    put_le(crc, ogg_crc(page), 4);
    file += page.replace(22, 4, crc);
}

void voice_encoder::encode(const int16_t *samples, int page_flags) {
    const int frame = rate / FRAMES_PER_SEC;
    unsigned char out[1500];
    double sum = 0;
    for (int i = 0; i < frame; i++) sum += (double)samples[i] * samples[i];
    levels.push_back((uint8_t)std::min(255.0, std::sqrt(sum / frame) / 32768.0 * 255.0 * 4.0));
    int n = opus_encode(enc, samples, frame, out, sizeof(out));
    granule += OPUS_RATE / FRAMES_PER_SEC;
    if (n > 0) write_page(std::string((char *)out, (size_t)n), page_flags);
}

void voice_encoder::add(const int16_t *samples, size_t count) {
    const size_t frame = (size_t)(rate / FRAMES_PER_SEC);
    pending.insert(pending.end(), samples, samples + count);
    size_t used = 0;
    for (; used + frame <= pending.size(); used += frame) encode(&pending[used], 0);
    pending.erase(pending.begin(), pending.begin() + (std::ptrdiff_t)used);
}

std::string voice_encoder::finish() {
    pending.resize((size_t)(rate / FRAMES_PER_SEC));
    encode(pending.data(), PAGE_LAST);
    return file;
}

double voice_encoder::seconds() const {
    return (double)levels.size() / FRAMES_PER_SEC;
}

std::string voice_encoder::waveform() const {
    size_t bars = std::min<size_t>(MAX_BARS, std::max<size_t>(1, levels.size() / 5));
    std::string out;
    for (size_t b = 0; b < bars && !levels.empty(); b++) {
        auto from = levels.begin() + (std::ptrdiff_t)(b * levels.size() / bars);
        auto to = levels.begin() + (std::ptrdiff_t)((b + 1) * levels.size() / bars);
        out += (char)*std::max_element(from, to);
    }
    return out;
}
