#include "audio_device.h"
#include "stream_log.h"

#include <pthread.h>

#define USER_SYSTEM 0xff
#define FORMAT_S16_MONO 0
#define FORMAT_S16_STEREO 1

/* These libraries have to be linked. Loaded with sceKernelLoadStartModule,
 * their first call gets the whole process halted. */
int sceAudioOutInit(void);
int sceAudioOutOpen(int user, int type, int index, uint32_t frames, uint32_t rate, uint32_t format);
int sceAudioOutOutput(int handle, const void *frames);
int sceAudioOutClose(int handle);
int sceAudioInOpen(int user, uint32_t type, uint32_t index, uint32_t frames, uint32_t rate, uint32_t format);
int sceAudioInInput(int handle, void *frames);
int sceAudioInClose(int handle);
int sceUserServiceInitialize(void *params);
int sceUserServiceGetForegroundUser(int *user);

static pthread_once_t g_once = PTHREAD_ONCE_INIT;

static void init_once(void) {
    int out = sceAudioOutInit(), user = sceUserServiceInitialize(NULL);
    slog("[sound] audio init %#x, user service init %#x\n", out, user);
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

int audio_in_open(int *out_rate) {
    int user = USER_SYSTEM;
    pthread_once(&g_once, init_once);
    sceUserServiceGetForegroundUser(&user);
    *out_rate = 48000;
    int h = sceAudioInOpen(user, 1, 0, AUDIO_IN_FRAMES, 48000, FORMAT_S16_MONO);
    if (h <= 0) slog("[sound] sceAudioInOpen failed: %#x\n", h);
    return h > 0 ? h : -1;
}

int audio_in_read(int handle, int16_t frames[AUDIO_IN_FRAMES]) {
    return sceAudioInInput(handle, frames);
}

void audio_in_close(int handle) {
    sceAudioInClose(handle);
}
