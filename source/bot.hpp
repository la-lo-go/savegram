#pragma once
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "telegram.hpp"

// The bot of the app. One worker thread does all the Telegram calls of the bot:
// - It checks the token (getMe). After an error it checks again every 30 s (for example, when the Wi-Fi connects later).
// - While the bot is online, it reads the updates (getUpdates) every 5 s and confirms them.
//   While a Detect waits for a message, it reads every 2 s.
//   It gives each update to one of three parts: chat detection, commands and documents.
// - It sends the messages that the UI thread queued with say().
// The UI thread and the worker share data only through the mutex or atomics.
struct BotStatus {
    enum State { Unset, Checking, Online, Offline, BadToken };
    std::atomic<int> state{Unset};  // a retry keeps the old state on screen until it ends

    void update(const std::string& token, const std::string& chatId);  // call on the UI thread in each frame
    std::string name() const;  // the bot user name; valid while the state is Online
    // Finds the chat of the user. A private chat that this session saw is used at once. Else the worker waits
    // up to 60 s for a new private message and polls every 2 s. Telegram removes the updates that were read.
    void detectChat();
    void cancelDetect();      // ends the wait of detectChat() with no result and no notice
    bool isDetecting() const;  // true while the wait of detectChat() runs
    int detectLeft() const;    // the seconds left of the wait; 0 when the time is over but the last read still runs
    bool hasChat() const;     // true when a found chat waits for takeChat()
    struct FoundChat {
        std::string id, who;  // who: the name of the sender, for the user to check
        bool asked = false;   // true when the Detect button asked for it: then it can replace a set chat ID
    };
    FoundChat takeChat();  // the chat found since the last call; id is "" when there is none
    std::string takeNotice();  // the error of the last detectChat(), or ""
    std::vector<std::string> takeCommands();  // names of the new commands from the chat, for example "backup"
    void say(const std::string& text);        // sends a text message to the chat
    // Documents from the chat, newest first, 20 at most. A new token or a new chat ID clears them.
    std::vector<TgDocument> documents();
    void stop();  // cancels the request and waits for the worker

private:
    using Clock = std::chrono::steady_clock;
    using Lock = std::unique_lock<std::mutex>;

    void loop();
    Clock::time_point step(Lock& l);
    void check(Lock& l);
    void resetSession();
    void setCommands(Lock& l);
    void flush(Lock& l);
    void poll(Lock& l);
    std::vector<TgUpdate> settle(std::vector<TgUpdate>& fresh, long long next, bool confirmed);
    void dispatch(const std::vector<TgUpdate>& updates);
    void onError(const std::string& err);
    void waitMore();
    void accept(const TgUpdate& u);
    ProgressFn alive();

    mutable std::mutex m;  // guards everything below, except cancel
    std::condition_variable cv;
    std::string token, chatId;  // the UI thread writes them in update()
    std::string cfgChat;        // the chat ID of the last update(): a change clears docs
    std::string botName, notice;
    std::string seenChat, seenWho;  // the newest private chat of this session, and its sender
    FoundChat found;
    std::deque<std::string> outbox;
    std::vector<std::string> commands;
    std::vector<TgDocument> docs;
    std::string checked;  // the token of the last check
    std::vector<TgUpdate> pending;  // a batch that was read, but its confirm failed: see settle()
    long long pendingNext = 0;
    long long offset = 0;  // the first update ID that the next getUpdates asks for
    bool quit = false, wake = false, detecting = false, commandsSet = false;
    Clock::time_point retryAt{}, pollAt{}, detectUntil{};
    std::atomic<bool> cancel{false};
    std::thread worker;  // last: it starts when the other members exist
};
