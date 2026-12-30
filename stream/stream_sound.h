#ifndef STREAM_SOUND_H
#define STREAM_SOUND_H

/* Plays audio attachments on the console, one at a time. Same calling
 * convention as stream_chat.h. */

#ifdef __cplusplus
extern "C" {
#endif

/* request is {"url": ...}. */
int stream_sound_play(const char *request, char **out);
int stream_sound_stop(char **out);
int stream_sound_status(char **out);

#ifdef __cplusplus
}
#endif

#endif
