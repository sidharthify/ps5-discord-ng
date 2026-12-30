#include "audio_device.h"
#include "stream_log.h"

#include <ps5/kernel.h>
#include <pthread.h>
#include <stdio.h>
#include <unistd.h>

#define USER_SYSTEM 0xff
#define FORMAT_S16_MONO 0
#define FORMAT_S16_STEREO 1

extern int sceKernelLoadStartModule(const char *path, size_t args, const void *argp,
                                    uint32_t flags, void *opt, int *res);

static struct {
    int (*out_init)(void);
    int (*out_open)(int user, int type, int index, uint32_t frames, uint32_t rate, uint32_t format);
    int (*out_output)(int handle, const void *frames);
    int (*out_close)(int handle);
    int (*in_open)(int user, uint32_t type, uint32_t index, uint32_t frames, uint32_t rate, uint32_t format);
    int (*in_input)(int handle, void *frames);
    int (*in_close)(int handle);
    int (*user_init)(void *params);
    int (*user_foreground)(int *user);
} g_dev;

static pthread_once_t g_once = PTHREAD_ONCE_INIT;

static void load_once(void) {
    const struct { const char *lib, *name; void **fn; } SYMS[] = {
        {"libSceAudioOut", "sceAudioOutInit", (void **)&g_dev.out_init},
        {"libSceAudioOut", "sceAudioOutOpen", (void **)&g_dev.out_open},
        {"libSceAudioOut", "sceAudioOutOutput", (void **)&g_dev.out_output},
        {"libSceAudioOut", "sceAudioOutClose", (void **)&g_dev.out_close},
        {"libSceAudioIn", "sceAudioInOpen", (void **)&g_dev.in_open},
        {"libSceAudioIn", "sceAudioInInput", (void **)&g_dev.in_input},
        {"libSceAudioIn", "sceAudioInClose", (void **)&g_dev.in_close},
        {"libSceUserService", "sceUserServiceInitialize", (void **)&g_dev.user_init},
        {"libSceUserService", "sceUserServiceGetForegroundUser", (void **)&g_dev.user_foreground},
    };
    for (size_t i = 0; i < sizeof(SYMS) / sizeof(SYMS[0]); i++) {
        char path[96];
        int res = 0;
        snprintf(path, sizeof(path), "/system/common/lib/%s.sprx", SYMS[i].lib);
        int lib = sceKernelLoadStartModule(path, 0, NULL, 0, NULL, &res);
        if (lib > 0) *SYMS[i].fn = (void *)kernel_dynlib_dlsym(getpid(), (uint32_t)lib, SYMS[i].name);
        if (!*SYMS[i].fn) slog("[sound] %s not found (%s=%#x)\n", SYMS[i].name, SYMS[i].lib, lib);
    }
    if (g_dev.out_init) g_dev.out_init();
    if (g_dev.user_init) g_dev.user_init(NULL);
}

int audio_out_open(void) {
    pthread_once(&g_once, load_once);
    if (!g_dev.out_open || !g_dev.out_output || !g_dev.out_close) return -1;
    int h = g_dev.out_open(USER_SYSTEM, 0, 0, AUDIO_OUT_FRAMES, 48000, FORMAT_S16_STEREO);
    if (h < 0) slog("[sound] sceAudioOutOpen failed: %#x\n", h);
    return h;
}

int audio_out_write(int handle, const int16_t frames[AUDIO_OUT_FRAMES * 2]) {
    return g_dev.out_output(handle, frames);
}

void audio_out_close(int handle) {
    g_dev.out_output(handle, NULL); /* waits for the last buffer */
    g_dev.out_close(handle);
}

/* Which of these the PS5 grants a payload isn't documented, so take the first
 * that opens, best quality first. */
int audio_in_open(int *out_rate) {
    static const struct { uint32_t type; int rate; } MODES[] = {{1, 48000}, {0, 48000}, {0, 16000}};
    pthread_once(&g_once, load_once);
    if (!g_dev.in_open || !g_dev.in_input || !g_dev.in_close) return -1;
    int foreground = USER_SYSTEM, h = -1;
    if (g_dev.user_foreground) g_dev.user_foreground(&foreground);
    const int users[] = {foreground, USER_SYSTEM};
    for (size_t u = 0; u < 2; u++) {
        for (size_t m = 0; m < sizeof(MODES) / sizeof(MODES[0]); m++) {
            h = g_dev.in_open(users[u], MODES[m].type, 0, AUDIO_IN_FRAMES, (uint32_t)MODES[m].rate, FORMAT_S16_MONO);
            slog("[sound] sceAudioInOpen(%s, type=%u, %d Hz): %#x\n", u ? "system" : "user", MODES[m].type,
                 MODES[m].rate, h);
            if (h > 0) {
                *out_rate = MODES[m].rate;
                return h;
            }
        }
    }
    return h < 0 ? h : -1;
}

int audio_in_read(int handle, int16_t frames[AUDIO_IN_FRAMES]) {
    return g_dev.in_input(handle, frames);
}

void audio_in_close(int handle) {
    g_dev.in_close(handle);
}
