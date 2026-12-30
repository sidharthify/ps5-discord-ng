#ifndef AUDIO_DEVICE_H
#define AUDIO_DEVICE_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* The PS5's speakers (48 kHz stereo) and microphone (mono), 16-bit samples.
 * Opening returns a handle, or a negative error. Reads and writes block. */
#define AUDIO_OUT_FRAMES 1024
#define AUDIO_IN_FRAMES  256

int audio_out_open(void);
int audio_out_write(int handle, const int16_t frames[AUDIO_OUT_FRAMES * 2]);
void audio_out_close(int handle);

int audio_in_open(int *out_rate);
int audio_in_read(int handle, int16_t frames[AUDIO_IN_FRAMES]);
void audio_in_close(int handle);

#ifdef __cplusplus
}
#endif

#endif
