#ifndef AUDIO_CODEC_H
#define AUDIO_CODEC_H

#include <cstdint>
#include <functional>
#include <memory>
#include <vector>

/* Decoded audio, read a block at a time. read fills interleaved frames and
 * returns how many, 0 at the end. */
struct audio_source {
    std::function<size_t(int16_t *out, size_t frames)> read;
    int rate = 0;
    int channels = 0;
    double duration = 0;
};

/* Opens Ogg Opus, MP3, WAV or FLAC. data must outlive the source. read is
 * empty when the format isn't one of those. */
audio_source audio_open(const uint8_t *data, size_t len);

/* Converts any source to 48 kHz stereo. */
class audio_converter {
public:
    explicit audio_converter(const audio_source &source);
    size_t read(int16_t *out, size_t frames);

private:
    bool next_frame();

    audio_source src;
    std::vector<int16_t> block;
    size_t block_frames = 0, block_pos = 0;
    int16_t prev[2] = {0, 0}, cur[2] = {0, 0};
    double step, offset = 1.0;
};

#endif
