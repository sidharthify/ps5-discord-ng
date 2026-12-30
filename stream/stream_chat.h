#ifndef STREAM_CHAT_H
#define STREAM_CHAT_H

/* Discord text chat for Game Base: the text channels and DMs the account can
 * open, recent messages of the open channel, and sending. */

#ifdef __cplusplus
#include <nlohmann/json.hpp>
#include <string>

struct chat_message {
    std::string id;
    std::string author_id;
    std::string author;
    std::string avatar;
    std::string text;
    std::string time;
    nlohmann::json media;
    nlohmann::json reactions;
};

/* Returns j[key] when it is a string, "" otherwise. */
std::string chat_str(const nlohmann::json &j, const char *key);

/* Parses a message object from the gateway or the REST API. */
chat_message chat_parse_message(const nlohmann::json &d);

/* Feed every gateway dispatch event here. */
void chat_on_event(const std::string &evt, const nlohmann::json &d, const std::string &token);

extern "C" {
#endif

/* Each call returns the HTTP status for the reply and a malloc'd JSON body in
 * *out (caller frees). All but channels can block on Discord for seconds. */
int stream_chat_channels(char **out);
/* before is a message ID to load older messages from, or "" for the latest. */
int stream_chat_messages(const char *channel_id, const char *before, char **out);
int stream_chat_send(const char *channel_id, const char *reply_to, const char *text, char **out);
/* emoji_id is "" for standard emoji. */
int stream_chat_react(const char *channel_id, const char *message_id, const char *emoji,
                      const char *emoji_id, int on, char **out);
/* GIFs matching query, or the trending ones when it is "". */
int stream_chat_gifs(const char *query, char **out);

#ifdef __cplusplus
}
#endif

#endif
