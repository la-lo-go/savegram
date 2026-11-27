#pragma once
#include <functional>
#include <string>
#include <vector>

#include "config.hpp"
#include "updates.hpp"

// Gets the upload fraction (0..1). Returns false to cancel.
using ProgressFn = std::function<bool(double)>;

// Each function returns an empty string on success, else the error text.

// Sends a file to the configured chat.
std::string tgSendDocument(const Config& cfg, const std::string& path, const std::string& filename,
                           const std::string& caption, ProgressFn progress);

// Sends a text message to the configured chat.
std::string tgSendMessage(const Config& cfg, const std::string& text, ProgressFn progress);

// Asks Telegram if the token is valid (getMe). Puts the bot name in username.
// A Telegram answer gives an error that starts with "Telegram:"; a network problem gives another text.
std::string tgCheckBot(const std::string& token, std::string& username, ProgressFn progress);

// Reads the new messages (getUpdates). A call with offset N confirms all updates with an ID below N.
// Use 0 for the first call. Updates go at the end of out.
std::string tgGetUpdates(const std::string& token, long long offset, int limit, std::vector<TgUpdate>& out,
                         ProgressFn progress);

// Sets the command list that Telegram shows in the chat with the bot (setMyCommands).
std::string tgSetCommands(const std::string& token, ProgressFn progress);

// Downloads a file that a user sent to the bot (getFile, then the file URL) into destPath.
// It stops with an error when the file is bigger than maxBytes. On error it removes destPath.
// The Bot API gives files up to 20 MB. The file link works for 1 hour after getFile (this call makes a new link).
// Telegram keeps the update of a message for 24 hours: after that, the file ID is not known to SaveGram.
std::string tgDownload(const std::string& token, const std::string& fileId, const std::string& destPath,
                       long long maxBytes, ProgressFn progress);
