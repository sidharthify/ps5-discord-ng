#ifndef STREAM_UPLOAD_H
#define STREAM_UPLOAD_H

/* Sending files from the console to a Discord channel. Same calling
 * convention as stream_chat.h. */

#ifdef __cplusplus
#include <string>

struct voice_note {
    std::string path, waveform;
    double seconds;
};

/* Sends a recording as a Discord voice message. */
int upload_voice(const char *channel_id, const char *reply_to, const voice_note &note, char **out);

extern "C" {
#endif

/* Media files in the drop folder, the console's captures and USB drives. */
int stream_upload_files(char **out);

/* Starts sending one listed file. request is {"path": ..., "content": ...}. */
int stream_upload_start(const char *channel_id, const char *reply_to, const char *request, char **out);

/* Progress of the current or last upload. */
int stream_upload_status(char **out);

int stream_upload_cancel(char **out);

#ifdef __cplusplus
}
#endif

#endif
