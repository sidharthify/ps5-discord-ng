#ifndef AUDIO_DEVICE_H
#define AUDIO_DEVICE_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* The PS5's speakers, 48 kHz stereo with 16-bit samples. Opening returns a
 * handle, or a negative error. Writes block. */
#define AUDIO_OUT_FRAMES 1024

int audio_out_open(void);
int audio_out_write(int handle, const int16_t frames[AUDIO_OUT_FRAMES * 2]);
void audio_out_close(int handle);

#ifdef __cplusplus
}
#endif

#endif
