#include "audio_device.h"
#include "stream_log.h"

#include <pthread.h>

#define USER_SYSTEM 0xff
#define FORMAT_S16_STEREO 1

/* This library has to be linked. Loaded with sceKernelLoadStartModule, its
 * first call gets the whole process halted. */
int sceAudioOutInit(void);
int sceAudioOutOpen(int user, int type, int index, uint32_t frames, uint32_t rate, uint32_t format);
int sceAudioOutOutput(int handle, const void *frames);
int sceAudioOutClose(int handle);

static pthread_once_t g_once = PTHREAD_ONCE_INIT;

static void init_once(void) {
    int rc = sceAudioOutInit();
    if (rc != 0) slog("[sound] sceAudioOutInit: %#x\n", rc);
}

int audio_out_open(void) {
    pthread_once(&g_once, init_once);
    int h = sceAudioOutOpen(USER_SYSTEM, 0, 0, AUDIO_OUT_FRAMES, 48000, FORMAT_S16_STEREO);
    if (h < 0) slog("[sound] sceAudioOutOpen failed: %#x\n", h);
    return h;
}

int audio_out_write(int handle, const int16_t frames[AUDIO_OUT_FRAMES * 2]) {
    return sceAudioOutOutput(handle, frames);
}

void audio_out_close(int handle) {
    sceAudioOutOutput(handle, NULL); /* waits for the last buffer */
    sceAudioOutClose(handle);
}
