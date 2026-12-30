#include "stream_sound.h"
#include "audio_codec.h"
#include "audio_device.h"
#include "stream_chat.h"

extern "C" {
#include "stream_log.h"
#include "stream_ws.h"
}

#include <algorithm>
#include <cstdlib>
#include <pthread.h>

using json = nlohmann::json;

#define MAX_AUDIO_BYTES (32u * 1024u * 1024u)

static pthread_mutex_t g_mtx = PTHREAD_MUTEX_INITIALIZER;
static pthread_mutex_t g_speaker_mtx = PTHREAD_MUTEX_INITIALIZER;

/* Starting or stopping playback bumps id, which ends the thread of the
 * previous one. */
static struct {
    unsigned id;
    std::string url, state = "idle", problem;
    double position, duration;
} g_play;

struct lock_guard {
    pthread_mutex_t *m;
    explicit lock_guard(pthread_mutex_t *mtx) : m(mtx) { pthread_mutex_lock(m); }
    ~lock_guard() { pthread_mutex_unlock(m); }
};

struct play_job {
    unsigned id;
    std::string url;
};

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
    if (!split_url(url, host, path)) return chat_reply_error(out, 400, "This audio can't be played.");
    play_job *job = new play_job{0, url};
    {
        lock_guard l(&g_mtx);
        job->id = ++g_play.id;
        g_play.url = url;
        g_play.state = "loading";
        g_play.problem = "";
        g_play.position = g_play.duration = 0;
    }
    pthread_t th;
    if (pthread_create(&th, NULL, play_thread, job) != 0) {
        delete job;
        return chat_reply_error(out, 500, "Can't start playback.");
    }
    pthread_detach(th);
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

extern "C" int stream_sound_status(char **out) {
    lock_guard l(&g_mtx);
    return chat_reply(out, 200, {
        {"ok", true},
        {"play", {{"url", g_play.url}, {"state", g_play.state}, {"position", g_play.position},
                  {"duration", g_play.duration}, {"problem", g_play.problem}}},
    });
}
