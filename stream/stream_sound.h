#ifndef STREAM_SOUND_H
#define STREAM_SOUND_H

/* Audio files in chat: playing them on the console and recording voice
 * messages. Same calling convention as stream_chat.h. */

#ifdef __cplusplus
extern "C" {
#endif

/* request is {"url": ...} for an attachment, or {} for the last recording. */
int stream_sound_play(const char *request, char **out);
int stream_sound_stop(char **out);

/* The microphone is only open between these two calls. */
int stream_voice_record(char **out);
int stream_voice_stop(char **out);
int stream_voice_send(const char *channel_id, const char *reply_to, char **out);

/* State of both the player and the recorder. */
int stream_sound_status(char **out);

#ifdef __cplusplus
}
#endif

#endif
