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
 * *out (caller frees). Messages and send can block on Discord for seconds. */
int stream_chat_channels(char **out);
int stream_chat_messages(const char *channel_id, char **out);
int stream_chat_send(const char *channel_id, const char *reply_to, const char *text, char **out);

#ifdef __cplusplus
}
#endif

#endif
