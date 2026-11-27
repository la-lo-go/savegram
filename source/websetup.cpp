#include "websetup.hpp"

#include <arpa/inet.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>

#include <cerrno>

#include "app.hpp"
#include "third_party/qrcodegen.h"
#include "webparse.hpp"

using namespace color;

static const int FIRST_PORT = 8080, LAST_PORT = 8089, MAX_CLIENTS = 8, CLIENT_MS = 3000;
static const int QR_MAX_VERSION = 6;  // 41 x 41 modules: room for the address of about 80 characters

// The page has no value of the Switch in it. The script reads the key from its own address,
// gets the values from /status and puts them in with textContent, value and placeholder: never as HTML.
static const char PAGE[] = R"HTML(<!doctype html>
<html lang="en"><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>SaveGram setup</title>
<style>
body{margin:0;padding:16px;background:#0f1117;color:#eceff5;font:16px system-ui,sans-serif}
main{max-width:440px;margin:0 auto}
h1{font-size:22px;margin:8px 0 16px}
label{display:block;margin:16px 0 6px;color:#8b93a5}
input{box-sizing:border-box;width:100%;padding:12px;font-size:16px;border:1px solid #3c4252;border-radius:8px;background:#1b1e27;color:#eceff5}
.row{display:flex;gap:12px;margin-top:20px}
button{flex:1;padding:14px;font-size:16px;border:0;border-radius:8px;background:#2aabee;color:#fff}
button.alt{background:#3c4252}
button:disabled{opacity:.5}
p{margin:16px 0 0;min-height:1.3em}
.bad{color:#eb5757}.ok{color:#4cc378}
</style></head><body><main>
<h1>SaveGram setup</h1>
<label for="token">Bot token</label>
<input id="token" type="password" autocomplete="off" autocapitalize="off" spellcheck="false" placeholder="Bot token">
<label for="chat">Chat ID</label>
<input id="chat" inputmode="numeric" autocomplete="off" placeholder="Chat ID">
<div class="row"><button id="save">Save</button><button id="detect" class="alt">Detect</button></div>
<p id="msg"></p>
<p id="bot"></p>
<p id="found"></p>
<script>
var K = new URLSearchParams(location.search).get("k") || "";
var $ = function (id) { return document.getElementById(id); };
var filled = false, detectStart = 0;
function call(path, body) {
  var opt = body === undefined ? {} : { method: "POST", headers: { "Content-Type": "application/x-www-form-urlencoded" }, body: body };
  return fetch(path + "?k=" + encodeURIComponent(K), opt).then(function (r) {
    if (!r.ok) throw new Error("HTTP " + r.status);
    return r.json();
  });
}
function say(id, text, cls) { var e = $(id); e.textContent = text; e.className = cls || ""; }
var BOT = { unset: "No bot token is set.", checking: "Checking the token...", offline: "The bot is offline (no link to Telegram).",
  badtoken: "Telegram does not accept the token." };
function botText(s) { return s.bot === "online" ? "Bot online: @" + s.name : BOT[s.bot] || ""; }
function show(s) {
  $("token").placeholder = s.token || "Bot token";
  if (!filled) { $("chat").value = s.chat; filled = true; }
  say("bot", botText(s), s.bot === "online" ? "ok" : s.bot === "badtoken" ? "bad" : "");
  var who = s.name ? "@" + s.name : "your bot";
  if (s.detect === "found") { $("chat").value = s.chat; say("found", "Chat found: " + s.chat, "ok"); }
  else if (s.detect === "waiting") say("found", "Send /start to " + who + " in Telegram.", "");
  else if (s.detect === "timeout") say("found", "No chat found. Send /start to " + who + ", then push Detect again.", "bad");
}
function refresh() {
  call("/status").then(show).catch(function () { say("msg", "Cannot reach the Switch. Is the setup screen still open?", "bad"); });
}
function act(path, body) {
  return call(path, body).then(function (r) {
    say("msg", r.msg, r.ok ? "ok" : "bad");
    refresh();
  }).catch(function () { say("msg", "Cannot reach the Switch.", "bad"); });
}
$("save").onclick = function () {
  var body = "token=" + encodeURIComponent($("token").value) + "&chat=" + encodeURIComponent($("chat").value);
  act("/save", body).then(function () { $("token").value = ""; });
};
$("detect").onclick = function () { act("/detect", ""); };
refresh();
setInterval(refresh, 2000);
</script></main></body></html>
)HTML";

// ---------------------------------------------------------------- server

static std::string hexKey() {
    u8 b[16];
    randomGet(b, sizeof b);
    static const char* HEX = "0123456789abcdef";
    std::string k;
    for (u8 c : b) k += HEX[c >> 4], k += HEX[c & 15];
    return k;
}

// The address of the Switch in the local network, or "" when it has none. nifm gives it in network byte order.
static std::string localIp(bool nifmReady) {
    in_addr addr;
    if (!nifmReady || R_FAILED(nifmGetCurrentIpAddress(&addr.s_addr))) return "";
    if (addr.s_addr == 0 || (addr.s_addr & 0xff) == 127) return "";  // no address, or loopback
    return inet_ntoa(addr);
}

static void setNonBlocking(int fd) { fcntl(fd, F_SETFL, fcntl(fd, F_GETFL, 0) | O_NONBLOCK); }

// A listening socket on this port, or -1 (for example, when the port is in use).
static int listenOn(int port) {
    int s = socket(AF_INET, SOCK_STREAM, 0);
    if (s < 0) return -1;
    int one = 1;
    setsockopt(s, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
    sockaddr_in sa{};
    sa.sin_family = AF_INET;
    sa.sin_addr.s_addr = htonl(INADDR_ANY);
    sa.sin_port = htons(port);
    if (bind(s, reinterpret_cast<sockaddr*>(&sa), sizeof sa) == 0 && listen(s, 4) == 0) {
        setNonBlocking(s);
        return s;
    }
    close(s);
    return -1;
}

static std::vector<u8> makeQr(const std::string& text) {
    std::vector<u8> qr(qrcodegen_BUFFER_LEN_FOR_VERSION(QR_MAX_VERSION)), tmp(qr.size());
    bool ok = qrcodegen_encodeText(text.c_str(), tmp.data(), qr.data(), qrcodegen_Ecc_LOW, qrcodegen_VERSION_MIN,
                                   QR_MAX_VERSION, qrcodegen_Mask_AUTO, true);
    if (!ok) qr.clear();
    return qr;
}

bool WebSetup::start(bool nifmReady) {
    stop();
    error.clear();
    detecting = false;
    std::string ip = localIp(nifmReady);
    if (ip.empty()) return error = "No network. Connect the Switch to Wi-Fi, then open this screen again.", false;
    for (int port = FIRST_PORT; port <= LAST_PORT && fd < 0; port++) {
        fd = listenOn(port);
        if (fd >= 0) key = hexKey(), url = "http://" + ip + ":" + std::to_string(port) + "/?k=" + key;
    }
    if (fd < 0) return error = "Cannot open a port (8080 to 8089) for the phone page.", false;
    qr = makeQr(url);
    return true;
}

void WebSetup::stop() {
    for (const Client& c : clients) close(c.fd);
    clients.clear();
    if (fd >= 0) close(fd);
    fd = -1;
    key.clear();  // no key, no match: nothing can pass after the stop
}

void WebSetup::acceptClients() {
    for (int i = 0; i < MAX_CLIENTS; i++) {
        int c = accept(fd, nullptr, nullptr);
        if (c < 0) return;
        if (clients.size() >= size_t(MAX_CLIENTS)) {
            close(c);
            continue;
        }
        setNonBlocking(c);
        clients.push_back({c, "", SDL_GetTicks() + CLIENT_MS});
    }
}

// ---------------------------------------------------------------- answers

struct Reply {
    int code;
    const char* type;
    std::string body;
};

static const char *JSON_TYPE = "application/json", *TEXT_TYPE = "text/plain; charset=utf-8";

static const char* reason(int code) {
    switch (code) {
        case 200: return "OK";
        case 400: return "Bad Request";
        case 403: return "Forbidden";
        case 404: return "Not Found";
        default: return "Payload Too Large";
    }
}

static void sendAll(int fd, const std::string& data) {
    size_t off = 0;
    while (off < data.size()) {
        ssize_t n = send(fd, data.data() + off, data.size() - off, 0);
        if (n <= 0) return;  // the client is gone, or the buffer is full: the answer is lost
        off += size_t(n);
    }
}

static void respond(int fd, const Reply& r) {
    sendAll(fd, std::string("HTTP/1.1 ") + std::to_string(r.code) + " " + reason(r.code) + "\r\nContent-Type: " + r.type +
                    "\r\nContent-Length: " + std::to_string(r.body.size()) +
                    "\r\nCache-Control: no-store\r\nReferrer-Policy: no-referrer\r\nConnection: close\r\n\r\n" + r.body);
}

static Reply answer(bool ok, const std::string& msg, bool busy = false) {
    return {200, JSON_TYPE,
            std::string("{\"ok\":") + (ok ? "true" : "false") + ",\"busy\":" + (busy ? "true" : "false") + ",\"msg\":\"" +
                jsonEscape(msg) + "\"}"};
}

static const char* botState(int s) {
    switch (s) {
        case BotStatus::Checking: return "checking";
        case BotStatus::Online: return "online";
        case BotStatus::Offline: return "offline";
        case BotStatus::BadToken: return "badtoken";
        default: return "unset";
    }
}

// idle: no Detect asked, or the page saw the result. waiting: the bot waits for a message (the timer is in BotStatus).
// found: the bot found a chat since the Detect. timeout: the wait ended with no chat (60 s, an error or a cancel).
// The page gets found and timeout one time: then the state goes back to idle.
static const char* detectState(WebSetup& w, const App& a) {
    if (!w.detecting) return "idle";
    // A found chat that main.cpp did not save yet still counts as waiting: the page must not read the old chat ID.
    bool found = a.chatsFound != w.foundAtStart, waiting = a.bot.isDetecting() || a.bot.hasChat();
    if (found || !waiting) w.detecting = false;
    return found ? "found" : waiting ? "waiting" : "timeout";
}

// The token is masked here. The full token never leaves the Switch.
static Reply status(WebSetup& w, App& a) {
    int s = a.bot.state.load();
    std::string name = s == BotStatus::Online ? a.bot.name() : "";
    return {200, JSON_TYPE,
            std::string("{\"bot\":\"") + botState(s) + "\",\"name\":\"" + jsonEscape(name) + "\",\"token\":\"" +
                jsonEscape(a.cfg.token.empty() ? "" : maskToken(a.cfg.token)) + "\",\"chat\":\"" + jsonEscape(a.cfg.chatId) +
                "\",\"busy\":" + (a.job ? "true" : "false") + ",\"detect\":\"" + detectState(w, a) + "\"}"};
}

// Reads the two fields of the form. Returns "" when they are good, or the error text.
static std::string readFields(const WebRequest& r, std::string& token, std::string& chat) {
    formValue(r.body, "token", token), formValue(r.body, "chat", chat);
    token = trimSpace(token), chat = trimSpace(chat);
    if (!token.empty() && !validToken(token)) return "The token has a wrong format.";
    if (!chat.empty() && !validChat(chat)) return "The chat ID must be a number.";
    return "";
}

// An empty field keeps the current value. The job reads the config on its thread, so nothing is written during a job.
static Reply save(App& a, const WebRequest& r) {
    if (a.job) return answer(false, "The Switch is busy. Try again in a moment.", true);
    std::string token, chat, err = readFields(r, token, chat);
    if (!err.empty()) return answer(false, err);
    if (token.empty() && chat.empty()) return answer(true, "Nothing to change.");
    if (!token.empty()) a.cfg.token = token;
    if (!chat.empty()) a.cfg.chatId = chat;
    bool saved = a.cfg.save();
    showToast(a, saved ? "Saved from the phone" : "Could not save to SD card", saved);
    return answer(saved, saved ? "Saved." : "The Switch could not write to the SD card.");
}

static Reply detect(WebSetup& w, App& a) {
    if (a.job) return answer(false, "The Switch is busy. Try again in a moment.", true);
    if (a.cfg.token.empty()) return answer(false, "Save the bot token first.");
    if (a.bot.state != BotStatus::Online) return answer(false, "The bot is not online yet. Wait a moment and try again.");
    w.detecting = true, w.foundAtStart = a.chatsFound;
    startDetectChat(a);  // the same path as the Detect button
    return answer(true, "Looking for your chat...");
}

static Reply route(WebSetup& w, App& a, const WebRequest& r) {
    if (!keyMatches(r.query, w.key)) return {403, TEXT_TYPE, "Forbidden"};
    bool get = r.method == "GET", post = r.method == "POST";
    if (get && r.path == "/") return {200, "text/html; charset=utf-8", PAGE};
    if (get && r.path == "/status") return status(w, a);
    if (post && r.path == "/save") return save(a, r);
    if (post && r.path == "/detect") return detect(w, a);
    return {404, TEXT_TYPE, "Not found"};
}

// Reads what the client sent in this frame. Returns true when the client is finished (answered, failed or too slow).
bool WebSetup::step(App& a, Client& c) {
    char buf[2048];
    ssize_t n = recv(c.fd, buf, sizeof buf, 0);
    if (n == 0) return true;  // the client closed
    if (n > 0) c.buf.append(buf, size_t(n));
    else if (errno != EAGAIN && errno != EWOULDBLOCK) return true;
    WebRequest req;
    switch (parseRequest(c.buf, req)) {
        case Parse::Incomplete: return SDL_TICKS_PASSED(SDL_GetTicks(), c.deadline);
        case Parse::Ok: respond(c.fd, route(*this, a, req)); break;
        case Parse::Bad: respond(c.fd, {400, TEXT_TYPE, "Bad request"}); break;
        case Parse::TooBig: respond(c.fd, {413, TEXT_TYPE, "Too big"}); break;
    }
    return true;
}

void WebSetup::poll(App& a) {
    if (fd < 0) return;
    acceptClients();
    for (size_t i = 0; i < clients.size();) {
        if (!step(a, clients[i])) {
            i++;
            continue;
        }
        close(clients[i].fd);
        clients.erase(clients.begin() + long(i));
    }
}

// ---------------------------------------------------------------- screen

void openPhone(App& a) {
    a.web.start(a.net.available);  // on failure, the screen shows the error
    a.screen = Screen::Phone;
}

void phoneInput(App& a, u64 down) {
    if (!(down & HidNpadButton_B)) return;
    a.web.stop();
    a.screen = Screen::Settings;
}

// The QR code: black modules on white, with a quiet zone of 4 modules.
static void drawQr(Ui& ui, const std::vector<u8>& qr, int top) {
    const SDL_Color WHITE{255, 255, 255, 255}, BLACK{0, 0, 0, 255};
    int n = qrcodegen_getSize(qr.data()), s = 360 / (n + 8), box = (n + 8) * s, x0 = (1280 - box) / 2;
    ui.rect(x0, top, box, box, WHITE, 8);
    for (int y = 0; y < n; y++)
        for (int x = 0; x < n; x++)
            if (qrcodegen_getModule(qr.data(), x, y)) ui.rect(x0 + (x + 4) * s, top + (y + 4) * s, s, s, BLACK);
}

void drawPhone(App& a) {
    Ui& ui = a.ui;
    const WebSetup& w = a.web;
    drawNetwork(a, 40 + ui.text("Set up with your phone", 40, 20, 40, TEXT));
    ui.text("Enter the bot token and the chat ID on your phone", 40, 70, 20, SUB);
    ui.rect(40, 104, 1200, 1, LINE);
    if (!w.error.empty()) {
        ui.text(w.error, 640, 330, 26, BAD, 1100, Align::Center);
    } else {
        const int top = 114;
        if (!w.qr.empty()) drawQr(ui, w.qr, top);
        ui.text(w.url, 640, 490, 24, TEXT, 1200, Align::Center);
        ui.text("1. Connect the phone to the same Wi-Fi as the Switch.  2. Scan the code with the camera.", 640, 540, 20, SUB, 1200,
                Align::Center);
        ui.text("3. Type the token and press Save.  The server stops when you close this screen.", 640, 572, 20, SUB, 1200,
                Align::Center);
        ui.text("Only people who see this code can use the page. The token goes without encryption in your network.", 640, 612,
                20, SUB, 1200, Align::Center);
    }
    ui.rect(40, 660, 1200, 1, LINE);
    ui.hint(40, "B", "Close", HidNpadButton_B);
}
