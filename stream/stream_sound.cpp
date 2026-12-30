#include "stream_sound.h"
#include "audio_codec.h"
#include "audio_device.h"
#include "stream_chat.h"
#include "stream_upload.h"

extern "C" {
#include "stream_log.h"
#include "stream_ws.h"
}

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <pthread.h>

using json = nlohmann::json;

#ifndef VOICE_PATH
#define VOICE_PATH "/data/discord-ng/voice-message.ogg"
#endif
#define MAX_AUDIO_BYTES (32u * 1024u * 1024u)
#define MAX_VOICE_SECS  300

static pthread_mutex_t g_mtx = PTHREAD_MUTEX_INITIALIZER;
static pthread_mutex_t g_speaker_mtx = PTHREAD_MUTEX_INITIALIZER;

/* Starting or stopping playback bumps id, which ends the thread of the
 * previous one. */
static struct {
    unsigned id;
    std::string url, state = "idle", problem;
    double position, duration;
} g_play;

static struct {
    bool active, stop, ready;
    double seconds;
    std::string waveform, problem;
} g_voice;

struct lock_guard {
    pthread_mutex_t *m;
    explicit lock_guard(pthread_mutex_t *mtx) : m(mtx) { pthread_mutex_lock(m); }
    ~lock_guard() { pthread_mutex_unlock(m); }
};

struct play_job {
    unsigned id;
    std::string url;
};

static bool start_thread(void *(*fn)(void *), void *arg) {
    pthread_t th;
    if (pthread_create(&th, NULL, fn, arg) != 0) return false;
    pthread_detach(th);
    return true;
}

static std::vector<uint8_t> read_file(const char *path) {
    std::vector<uint8_t> data;
    FILE *f = fopen(path, "rb");
    if (!f) return data;
    uint8_t buf[4096];
    while (size_t n = fread(buf, 1, sizeof(buf), f)) data.insert(data.end(), buf, buf + n);
    fclose(f);
    return data;
}

/* Splits an attachment URL. Only Discord's own file hosts are allowed. */
static bool split_url(const std::string &url, std::string &host, std::string &path) {
    static const char *const HOSTS[] = {"cdn.discordapp.com", "media.discordapp.net"};
    for (const char *h : HOSTS) {
        std::string prefix = std::string("https://") + h;
        if (url.compare(0, prefix.size() + 1, prefix + "/") != 0) continue;
        host = h;
        path = url.substr(prefix.size());
        return path.find_first_of(" \r\n") == std::string::npos;
    }
    return false;
}

static std::vector<uint8_t> load_audio(const std::string &url) {
    std::string host, path;
    if (url.empty()) return read_file(VOICE_PATH);
    if (!split_url(url, host, path)) return {};
    char *body = NULL;
    size_t len = 0;
    int status = stream_https_get(host.c_str(), path.c_str(), &body, &len, MAX_AUDIO_BYTES);
    std::vector<uint8_t> data;
    if (status == 200) data.assign(body, body + len);
    free(body);
    return data;
}

/* Returns false once this playback was replaced or stopped. */
static bool set_play_state(unsigned id, const char *state, double position, double duration, const char *problem) {
    lock_guard l(&g_mtx);
    if (g_play.id != id) return false;
    g_play.state = state;
    g_play.position = position;
    g_play.duration = duration;
    g_play.problem = problem;
    return true;
}

static const char *play_audio(unsigned id, const std::string &url) {
    std::vector<uint8_t> data = load_audio(url);
    if (data.empty()) return "Can't load this audio.";
    audio_source source = audio_open(data.data(), data.size());
    if (!source.read) return "This audio format isn't supported.";

    lock_guard speaker(&g_speaker_mtx);
    if (!set_play_state(id, "playing", 0, source.duration, "")) return "";
    int handle = audio_out_open();
    if (handle < 0) return "The PS5 didn't let us play sound.";
    audio_converter pcm(source);
    int16_t block[AUDIO_OUT_FRAMES * 2];
    uint64_t played = 0;
    while (size_t n = pcm.read(block, AUDIO_OUT_FRAMES)) {
        std::fill(block + n * 2, block + AUDIO_OUT_FRAMES * 2, (int16_t)0);
        if (audio_out_write(handle, block) < 0) break;
        played += n;
        if (!set_play_state(id, "playing", (double)played / 48000, source.duration, "")) break;
    }
    audio_out_close(handle);
    return "";
}

static void *play_thread(void *arg) {
    play_job *job = (play_job *)arg;
    const char *problem = play_audio(job->id, job->url);
    if (problem[0]) slog("[sound] playback failed: %s\n", problem);
    set_play_state(job->id, "idle", 0, 0, problem);
    delete job;
    return NULL;
}

extern "C" int stream_sound_play(const char *request, char **out) {
    json req = json::parse(request ? request : "", nullptr, false);
    std::string host, path, url = chat_str(req, "url");
    if (!url.empty() && !split_url(url, host, path)) return chat_reply_error(out, 400, "This audio can't be played.");
    play_job *job = new play_job{0, url};
    {
        lock_guard l(&g_mtx);
        job->id = ++g_play.id;
        g_play.url = url;
        g_play.state = "loading";
        g_play.problem = "";
        g_play.position = g_play.duration = 0;
    }
    if (!start_thread(play_thread, job)) {
        delete job;
        return chat_reply_error(out, 500, "Can't start playback.");
    }
    return stream_sound_status(out);
}

extern "C" int stream_sound_stop(char **out) {
    {
        lock_guard l(&g_mtx);
        g_play.id++;
        g_play.state = "idle";
        g_play.problem = "";
    }
    return stream_sound_status(out);
}

static const char *record_voice(voice_encoder *&encoder) {
    int rate = 0, handle = audio_in_open(&rate);
    if (handle < 0) return "The PS5 didn't let us use the microphone.";
    encoder = new voice_encoder(rate);
    int16_t block[AUDIO_IN_FRAMES];
    const char *problem = "";
    while (encoder->seconds() < MAX_VOICE_SECS) {
        if (audio_in_read(handle, block) < 0) {
            problem = "The microphone stopped working.";
            break;
        }
        encoder->add(block, AUDIO_IN_FRAMES);
        lock_guard l(&g_mtx);
        g_voice.seconds = encoder->seconds();
        if (g_voice.stop) break;
    }
    audio_in_close(handle);
    return problem;
}

static void *record_thread(void *) {
    voice_encoder *encoder = nullptr;
    const char *problem = record_voice(encoder);
    bool saved = false;
    if (encoder && encoder->seconds() > 0) {
        std::string data = encoder->finish();
        FILE *f = fopen(VOICE_PATH, "wb");
        saved = f && fwrite(data.data(), 1, data.size(), f) == data.size();
        if (f && fclose(f) != 0) saved = false;
        if (!saved) problem = "Can't save the recording.";
    }
    lock_guard l(&g_mtx);
    g_voice.active = false;
    g_voice.ready = saved;
    g_voice.problem = problem;
    if (saved) g_voice.waveform = encoder->waveform();
    delete encoder;
    return NULL;
}

extern "C" int stream_voice_record(char **out) {
    char *ignored = NULL;
    stream_sound_stop(&ignored);
    free(ignored);
    {
        lock_guard l(&g_mtx);
        if (g_voice.active) return chat_reply_error(out, 409, "Already recording.");
        g_voice.active = true;
        g_voice.stop = g_voice.ready = false;
        g_voice.seconds = 0;
        g_voice.problem = "";
    }
    if (!start_thread(record_thread, NULL)) {
        lock_guard l(&g_mtx);
        g_voice.active = false;
        return chat_reply_error(out, 500, "Can't start recording.");
    }
    return stream_sound_status(out);
}

extern "C" int stream_voice_stop(char **out) {
    {
        lock_guard l(&g_mtx);
        g_voice.stop = true;
    }
    return stream_sound_status(out);
}

extern "C" int stream_voice_send(const char *channel_id, const char *reply_to, char **out) {
    voice_note note;
    {
        lock_guard l(&g_mtx);
        if (!g_voice.ready) return chat_reply_error(out, 400, "Record something first.");
        note = {VOICE_PATH, g_voice.waveform, g_voice.seconds};
    }
    return upload_voice(channel_id, reply_to, note, out);
}

extern "C" int stream_sound_status(char **out) {
    lock_guard l(&g_mtx);
    return chat_reply(out, 200, {
        {"ok", true},
        {"play", {{"url", g_play.url}, {"state", g_play.state}, {"position", g_play.position},
                  {"duration", g_play.duration}, {"problem", g_play.problem}}},
        {"voice", {{"active", g_voice.active}, {"ready", g_voice.ready}, {"seconds", g_voice.seconds},
                   {"problem", g_voice.problem}}},
    });
}
