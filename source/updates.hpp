#pragma once
#include <string>
#include <vector>

// A file that a user sent to the bot.
struct TgDocument {
    std::string fileId, fileName;
    long long size = 0;  // bytes; 0 when Telegram does not say
    long long date = 0;  // Unix time of the message
};

// One entry of a getUpdates answer. Only messages are kept.
// The text comes from a Telegram user: treat it as untrusted.
struct TgUpdate {
    long long id = 0;
    std::string chatId;  // empty when the update has no message
    bool isPrivate = false;  // the chat type is "private"
    std::string text;
    std::string sender;  // first name or @username of the sender; empty when unknown
    bool hasDocument = false;
    TgDocument doc;
};

// A batch was read, but the call that confirms it failed. Telegram may or may not have applied the confirm.
// fresh is the next successful getUpdates from the same offset. pendingNext is the offset that confirms the batch.
// Returns true when Telegram forgot the batch: it must run now. Returns false when fresh holds it again.
bool pendingGone(long long pendingNext, const std::vector<TgUpdate>& fresh);

// Reads the body of a getUpdates answer. Updates that have no ID are skipped.
// Returns an empty string on success, else the error text.
std::string parseUpdates(const std::string& body, std::vector<TgUpdate>& out);
