#include "bot.hpp"

#include <algorithm>
#include <cctype>
#include <climits>

using std::chrono::hours;
using std::chrono::seconds;

static const seconds POLL_EVERY(5), DETECT_EVERY(2), DETECT_WAIT(60), RETRY_EVERY(30);
static const size_t MAX_DOCS = 20;

// Telegram answers 401 Unauthorized or 404 Not Found to a bad token. Other errors can pass.
static BotStatus::State result(const std::string& err) {
    if (err.empty()) return BotStatus::Online;
    bool bad = err.find("Unauthorized") != std::string::npos || err.find("Not Found") != std::string::npos;
    return bad ? BotStatus::BadToken : BotStatus::Offline;
}

// The offset that confirms all these updates. An ID at the limit of the number range is ignored.
static long long nextOffset(long long from, const std::vector<TgUpdate>& updates) {
    for (const TgUpdate& u : updates)
        if (u.id < LLONG_MAX) from = std::max(from, u.id + 1);
    return from;
}

// Tells Telegram to forget the updates below next. One update is enough for the call.
static std::string confirm(const std::string& token, long long next, ProgressFn alive) {
    std::vector<TgUpdate> ignored;
    return tgGetUpdates(token, next, 1, ignored, alive);
}

// Reads the updates from offset next, then confirms them. fetchOk is true when the read worked,
// also when the confirm failed. On return, next is the offset that confirms the batch.
static std::string readBatch(const std::string& token, std::vector<TgUpdate>& updates, long long& next, bool& fetchOk,
                             ProgressFn alive) {
    std::string err = tgGetUpdates(token, next, 100, updates, alive);
    fetchOk = err.empty();
    if (!fetchOk || updates.empty()) return err;
    next = nextOffset(next, updates);
    return confirm(token, next, alive);
}

// "/Backup@MyBot now" gives "backup".
static std::string commandName(const std::string& text) {
    std::string n = text.substr(1, text.find_first_of(" @\n", 1) - 1);
    std::transform(n.begin(), n.end(), n.begin(), [](unsigned char c) { return std::tolower(c); });
    return n;
}

// ---------------------------------------------------------------- UI thread

void BotStatus::update(const std::string& t, const std::string& chat) {
    Lock l(m);
    if (!worker.joinable()) worker = std::thread([this] { loop(); });
    chatId = chat;
    if (chat != cfgChat) docs.clear(), cfgChat = chat;  // a ZIP from the old chat must not stay in the restore list
    if (t == token) return;
    token = t;
    wake = true;
    cv.notify_one();
}

std::string BotStatus::name() const {
    Lock l(m);
    return botName;
}

void BotStatus::detectChat() {
    Lock l(m);
    if (!seenChat.empty()) {  // the updates of this chat are gone from Telegram: use what the session saw
        found = {seenChat, seenWho, true};
        chatId = seenChat;
        return;
    }
    detecting = wake = true;
    detectUntil = Clock::now() + DETECT_WAIT;
    pollAt = Clock::now();
    cv.notify_one();
}

void BotStatus::cancelDetect() {
    Lock l(m);
    detecting = false;
}

bool BotStatus::isDetecting() const {
    Lock l(m);
    return detecting;
}

int BotStatus::detectLeft() const {
    Lock l(m);
    long long ms = std::chrono::duration_cast<std::chrono::milliseconds>(detectUntil - Clock::now()).count();
    return int(std::max(0LL, (ms + 999) / 1000));
}

bool BotStatus::hasChat() const {
    Lock l(m);
    return !found.id.empty();
}

BotStatus::FoundChat BotStatus::takeChat() {
    Lock l(m);
    FoundChat f;
    std::swap(f, found);
    return f;
}

std::string BotStatus::takeNotice() {
    Lock l(m);
    std::string n;
    n.swap(notice);
    return n;
}

std::vector<std::string> BotStatus::takeCommands() {
    Lock l(m);
    std::vector<std::string> c;
    c.swap(commands);
    return c;
}

void BotStatus::say(const std::string& text) {
    Lock l(m);
    outbox.push_back(text);
    wake = true;
    cv.notify_one();
}

std::vector<TgDocument> BotStatus::documents() {
    Lock l(m);
    return docs;
}

void BotStatus::stop() {
    {
        Lock l(m);
        quit = true;
        cancel = true;
        cv.notify_one();
    }
    if (worker.joinable()) worker.join();
}

// ---------------------------------------------------------------- worker thread
// The worker holds the mutex, and it releases the mutex only for a network call.

ProgressFn BotStatus::alive() {
    return [this](double) { return !cancel; };
}

void BotStatus::loop() {
    Lock l(m);
    while (!quit) {
        Clock::time_point next = step(l);
        cv.wait_until(l, next, [this] { return quit || wake; });
        wake = false;
    }
}

// Does the work that is due. Returns the time of the next work.
BotStatus::Clock::time_point BotStatus::step(Lock& l) {
    bool failed = state == Offline || state == BadToken;
    if (token != checked || (failed && Clock::now() >= retryAt)) check(l);
    if (state == Unset) return Clock::now() + hours(1);  // a new token wakes the worker
    if (state != Online) return retryAt;
    flush(l);
    if (!commandsSet) setCommands(l);
    if (Clock::now() >= pollAt) poll(l);
    return pollAt;
}

// A new bot has new updates, new documents and a new command list.
void BotStatus::resetSession() {
    commandsSet = false;
    offset = 0;
    docs.clear();
    if (detecting) notice = "The bot token changed. Push Detect again.";
    detecting = false;
    commands.clear();
    outbox.clear();
    pending.clear();
    seenChat.clear();
    found = FoundChat();
    pollAt = Clock::now();
}

void BotStatus::check(Lock& l) {
    std::string t = token;
    if (t != checked) {
        state = t.empty() ? Unset : Checking;
        resetSession();
    }
    checked = t;
    if (t.empty()) return;
    l.unlock();
    std::string name, err = tgCheckBot(t, name, alive());
    l.lock();
    botName = name;
    retryAt = Clock::now() + (err.empty() ? seconds(0) : RETRY_EVERY);
    state = result(err);
}

void BotStatus::setCommands(Lock& l) {
    std::string t = token;
    l.unlock();
    std::string err = tgSetCommands(t, alive());
    l.lock();
    commandsSet = err.empty() && t == token;  // on an error, the next step tries again
}

void BotStatus::flush(Lock& l) {
    while (!outbox.empty() && !quit) {
        Config cfg;
        cfg.token = token;
        cfg.chatId = chatId;
        std::string text = std::move(outbox.front());
        outbox.pop_front();
        l.unlock();
        tgSendMessage(cfg, text, alive());  // an error drops the message
        l.lock();
    }
}

void BotStatus::poll(Lock& l) {
    std::string t = token;
    long long from = offset;
    std::vector<TgUpdate> updates;
    l.unlock();
    long long next = from;
    bool fetchOk = false;
    std::string err = readBatch(t, updates, next, fetchOk, alive());
    l.lock();
    pollAt = Clock::now() + POLL_EVERY;
    if (t != token) return;  // the new bot starts its own session
    if (!err.empty()) onError(err);
    std::vector<TgUpdate> run = fetchOk ? settle(updates, next, err.empty()) : std::vector<TgUpdate>();
    dispatch(run);
    waitMore();
    if (offset > from) pollAt = Clock::now();  // read again at once: more updates can wait
}

// A read failed. A revoked token sets the state and ends a Detect that waits. Other errors can pass: the wait goes on.
void BotStatus::onError(const std::string& err) {
    if (result(err) != BadToken) return;
    state = BadToken, retryAt = Clock::now() + RETRY_EVERY;
    if (detecting) detecting = false, notice = err;
}

// A Detect that found nothing yet: read again soon, or end at the time limit.
void BotStatus::waitMore() {
    if (!detecting) return;
    Clock::time_point now = Clock::now();
    if (now >= detectUntil) {
        detecting = false;
        notice = "No new message from your chat. Send /start to @" + botName + " and push Detect again.";
    } else {
        pollAt = std::min(now + DETECT_EVERY, detectUntil);
    }
}

// Decides which updates are safe to run. A batch runs only after its confirm worked.
// If the confirm failed, Telegram may still have applied it, and a new read cannot show that.
// So the batch waits in pending. The next good read decides: if the pending IDs are gone, run the batch;
// if they come again, drop the pending batch, because the new read holds it. No command runs twice.
std::vector<TgUpdate> BotStatus::settle(std::vector<TgUpdate>& fresh, long long next, bool confirmed) {
    std::vector<TgUpdate> run;
    if (!pending.empty()) {
        if (pendingGone(pendingNext, fresh)) run = std::move(pending), offset = pendingNext;
        pending.clear();
    }
    if (fresh.empty()) return run;
    if (confirmed) run.insert(run.end(), fresh.begin(), fresh.end()), offset = next;
    else pending = fresh, pendingNext = next;
    return run;
}

// Gives each update to chat detection, commands or documents. Updates from other chats are dropped.
void BotStatus::dispatch(const std::vector<TgUpdate>& updates) {
    bool newPrivate = false;
    for (const TgUpdate& u : updates) {
        if (u.isPrivate) seenChat = u.chatId, seenWho = u.sender, newPrivate = true;
        if (!chatId.empty() && u.chatId == chatId) accept(u);  // the batch that finds the chat drops its commands
    }
    // Both an automatic find and a Detect need a new private message. A Detect that waits has no seen chat at its start.
    if (!newPrivate || !(detecting || chatId.empty())) return;
    found = {seenChat, seenWho, detecting};
    chatId = seenChat;
    detecting = false;
}

// An update from the configured chat: a command, or a document for the restore list.
void BotStatus::accept(const TgUpdate& u) {
    if (!u.text.empty() && u.text[0] == '/') commands.push_back(commandName(u.text));
    if (!u.hasDocument) return;
    docs.insert(docs.begin(), u.doc);
    if (docs.size() > MAX_DOCS) docs.erase(docs.begin() + MAX_DOCS, docs.end());
}
