#include <algorithm>

#include "app.hpp"
#include "telegram.hpp"
#include "webparse.hpp"

using namespace color;

enum Item { PHONE, TOKEN, CHAT, TEST, INTERVAL, DONE, ITEM_COUNT };
static const int ROW_Y = 284, ROW_STEP = 62, ROW_H = 56;

static const char* LABELS[ITEM_COUNT] = {"Set up with your phone", "Bot token", "Chat ID",
                                         "Test bot", "Send mode", "Done"};
static const char* MISSING = "Not set";
static bool detectFocus = false;  // the focus is on the "Detect" button of the chat ID row

// "Detect" needs the bot token: without it, the button is grey and does nothing.
static bool canDetect(const App& a) { return !a.cfg.token.empty(); }

// When the cursor comes to a new row, the focus is on "Detect" if it is enabled, else on the field.
static int lastRow = -1;
static void syncFocus(const App& a) {
    if (a.settingsCursor == lastRow) return;
    lastRow = a.settingsCursor;
    detectFocus = lastRow == CHAT && canDetect(a);
}

// Opens the system keyboard with value as the initial text. Returns false when the user cancels.
static bool editText(const char* header, const char* guide, std::string& value, bool numeric) {
    SwkbdConfig kbd;
    if (R_FAILED(swkbdCreate(&kbd, 0))) return false;  // edit() then changes nothing
    swkbdConfigMakePresetDefault(&kbd);
    if (numeric) {
        swkbdConfigSetType(&kbd, SwkbdType_NumPad);
        swkbdConfigSetLeftOptionalSymbolKey(&kbd, "-");  // group chat IDs are negative
    }
    swkbdConfigSetHeaderText(&kbd, header);
    swkbdConfigSetGuideText(&kbd, guide);
    swkbdConfigSetInitialText(&kbd, value.c_str());
    swkbdConfigSetStringLenMax(&kbd, 128);
    char out[128 * 3 + 1] = {};  // 128 UTF-16 characters as UTF-8
    Result rc = swkbdShow(&kbd, out, sizeof out);
    swkbdClose(&kbd);
    if (R_FAILED(rc)) return false;
    std::string s = out;
    size_t a = s.find_first_not_of(" \t"), b = s.find_last_not_of(" \t");
    value = a == std::string::npos ? "" : s.substr(a, b - a + 1);
    return true;
}

// The bot worker finds the chat. It can wait for a message: main.cpp shows the wait dialog and the result (takeFoundChat).
void startDetectChat(App& a) {
    if (a.cfg.token.empty()) return showToast(a, "First enter the bot token", false);
    if (a.bot.state != BotStatus::Online) return showToast(a, "The bot is not online yet. Try again.", false);
    a.bot.detectChat();
}

static void startTest(App& a) {
    if (!a.cfg.ready()) return showToast(a, "Token or chat ID is missing", false);
    startJob(a, "Test bot", [&cfg = a.cfg](Progress& p) {
        p.setText("Sending message...");
        std::string err = tgSendMessage(cfg, "SaveGram is connected. Backups will arrive in this chat.",
                                        [&p](double) { return !p.cancel; });
        p.ok = err.empty();
        p.setText(err.empty() ? "Message sent. Check Telegram." : err);
    });
}

static void edit(App& a, std::string& field, const char* header, const char* guide, bool numeric) {
    bool changed = editText(header, guide, field, numeric);
    a.resyncPad = true;
    if (!changed) return;
    bool saved = a.cfg.save();
    showToast(a, saved ? std::string(header) + " saved" : "Could not save to SD card", saved);
}

static void leave(App& a) {
    a.screen = Screen::Saves;
    a.setup = false;
    lastRow = -1;  // the next visit sets the focus again
}

// The values are saved when they change. This saves again, so the user sees that it worked.
static void finish(App& a) {
    bool saved = a.cfg.save();
    leave(a);
    if (!saved) showToast(a, "Could not save to SD card", false);
    else if (!a.cfg.ready()) showToast(a, "Bot not set up. Press [-] to open Settings later.", false);
    else showToast(a, "Settings saved", true);
}

static void activate(App& a, int item) {
    switch (item) {
        case TOKEN: return edit(a, a.cfg.token, "Bot token", "Enter the token from @BotFather", false);
        case CHAT: return edit(a, a.cfg.chatId, "Chat ID", "Chat number (groups start with -)", true);
        case PHONE: return openPhone(a);
        case TEST: return startTest(a);
        case DONE: return finish(a);
        default: return nextInterval(a, 1);
    }
}

// Left and Right change the send mode, or move the focus between the chat ID field and "Detect".
static void sideInput(App& a, u64 down) {
    bool left = down & HidNpadButton_AnyLeft;
    if (!left && !(down & HidNpadButton_AnyRight)) return;
    if (a.settingsCursor == INTERVAL) nextInterval(a, left ? -1 : 1);
    if (a.settingsCursor == CHAT) detectFocus = left && canDetect(a);
}

// Y or A on "Detect" detects the chat. A tap on the chat ID row presses X: it edits the field.
static void pressInput(App& a, u64 down) {
    bool chat = a.settingsCursor == CHAT, tapped = chat && (down & HidNpadButton_X);
    if (tapped) detectFocus = false;
    if (chat && canDetect(a) && ((down & HidNpadButton_Y) || (detectFocus && (down & HidNpadButton_A)))) {
        detectFocus = true;
        startDetectChat(a);
    } else if ((down & HidNpadButton_A) || tapped) activate(a, a.settingsCursor);
}

void settingsInput(App& a, u64 down, u64 held) {
    syncFocus(a);  // a tap can move the cursor before this call
    if (down & (HidNpadButton_B | HidNpadButton_Minus)) return leave(a);  // the screen is closed: no more input
    u64 k = navStep(down, held);
    int d = (k & HidNpadButton_AnyUp) ? -1 : (k & HidNpadButton_AnyDown) ? 1 : 0;
    a.settingsCursor = std::clamp(a.settingsCursor + d, 0, ITEM_COUNT - 1);
    syncFocus(a);
    sideInput(a, down);
    pressInput(a, down);
}

static std::string value(const App& a, int item) {
    switch (item) {
        case TOKEN: return a.cfg.token.empty() ? MISSING : maskToken(a.cfg.token);
        case PHONE: return "Scan QR code >";
        case CHAT: return !a.cfg.chatId.empty() ? a.cfg.chatId : a.bot.state == BotStatus::Online ? "Waiting for /start..." : MISSING;
        case INTERVAL: return "<   " + intervalLabel(a.cfg.intervalHours) + "   >";
        default: return "";
    }
}

// Step 3 changes with the state, so the user always sees the next thing to do.
static std::string chatStep(const App& a) {
    if (!a.cfg.chatId.empty()) return "3. Chat found. Press \"Test bot\" to check it.";
    if (a.bot.state != BotStatus::Online) return "3. Then send /start to your bot in Telegram. SaveGram finds the chat by itself.";
    return "3. Now in Telegram, search @" + a.bot.name() + " and send /start. SaveGram finds the chat by itself.";
}

static void drawHelp(App& a) {
    const std::string lines[] = {
        "1. In Telegram, open @BotFather, send /newbot and follow the steps. You get a token.",
        "2. Easiest: choose \"Set up with your phone\", scan the QR code and enter the token there.",
        chatStep(a),
        std::string("You can also edit ") + CONFIG_PATH + " on a PC (bot_token and chat_id).",
    };
    a.ui.rect(40, 120, 1200, 152, CARD, 14);
    for (int i = 0; i < 4; i++) a.ui.text(lines[i], 64, 136 + i * 32, 21, i >= 2 ? ACCENT : TEXT, 1150);
}

// The "Detect" button at x, before the chat ID value: a tap presses Y. Grey and without a key when there is no token.
static void drawDetect(App& a, int x, int y) {
    bool on = canDetect(a);
    if (on && detectFocus && a.settingsCursor == CHAT) a.ui.rect(x - 4, y + 6, 132, 44, TEXT, 22);  // white outline
    a.ui.rect(x, y + 10, 124, 36, on ? ACCENT : LINE, 18);
    a.ui.text("Detect", x + 62, y + 15, 22, on ? TEXT : SUB, 0, Align::Center);
    a.ui.hit({x - 10, y, 150, ROW_H}, on ? HidNpadButton_Y : 0, &a.settingsCursor, CHAT);
}

// The "Detect" button, and the outline of the value when the focus is on the field.
static void drawChatExtras(App& a, const std::string& v, int y, bool hi) {
    int vw = std::min(a.ui.width(v, 22), 640);  // 640 px keeps the value clear of "Detect"
    drawDetect(a, 1214 - vw - 8 - 14 - 124, y);  // 8 px outline, 14 px gap, 124 px button
    if (!hi || (detectFocus && canDetect(a))) return;
    a.ui.rect(1214 - vw - 8, y + 8, vw + 16, 40, TEXT, 20);
    a.ui.rect(1214 - vw - 5, y + 11, vw + 10, 34, CARD_HI, 17);
}

// Tap a row: select it and press A. On the chat ID row it presses X, so that the field gets the focus.
// On the interval row, the "<" and ">" areas press Left and Right.
static void drawItem(App& a, int i, int y) {
    bool hi = i == a.settingsCursor;
    a.ui.rect(40, y, 1200, ROW_H, hi ? CARD_HI : CARD, 12);
    a.ui.hit({40, y, 1200, ROW_H}, i == CHAT ? HidNpadButton_X : HidNpadButton_A, &a.settingsCursor, i);
    a.ui.text(LABELS[i], 66, y + 13, 24, TEXT);
    std::string v = value(a, i);
    SDL_Color vc = v == MISSING ? BAD : i == PHONE ? ACCENT : SUB;
    if (i == CHAT) drawChatExtras(a, v, y, hi);
    int w = a.ui.text(v, 1214, y + 15, 22, vc, 640, Align::Right);
    if (i != INTERVAL) return;
    a.ui.hit({1214 - w - 40, y, 100, ROW_H}, HidNpadButton_Left, &a.settingsCursor, i);
    a.ui.hit({1160, y, 80, ROW_H}, HidNpadButton_Right, &a.settingsCursor, i);
}

// The last row is a button: it leaves the settings.
static void drawDone(App& a, int y) {
    bool hi = a.settingsCursor == DONE;
    a.ui.rect(40, y, 1200, ROW_H, hi ? ACCENT : CARD, 12);
    a.ui.hit({40, y, 1200, ROW_H}, HidNpadButton_A, &a.settingsCursor, DONE);
    a.ui.text(a.setup ? "Save and continue" : LABELS[DONE], 640, y + 13, 24, hi ? TEXT : ACCENT, 0, Align::Center);
}

void drawSettings(App& a) {
    drawNetwork(a, 40 + a.ui.text(a.setup ? "Welcome to SaveGram" : "Settings", 40, 20, 40, TEXT));
    a.ui.text(a.setup ? "First start: connect the app to your Telegram bot" : "Connection to your Telegram bot",
              40, 70, 20, SUB);
    a.ui.rect(40, 104, 1200, 1, LINE);
    drawHelp(a);
    for (int i = 0; i < DONE; i++) drawItem(a, i, ROW_Y + i * ROW_STEP);
    drawDone(a, 660 - 8 - ROW_H);
    a.ui.rect(40, 660, 1200, 1, LINE);
    bool chat = a.settingsCursor == CHAT;
    const char* action = chat ? (detectFocus && canDetect(a) ? "Detect" : "Edit") : a.settingsCursor == INTERVAL ? "Change" : "Select";
    int x = a.ui.hint(40, "A", action, HidNpadButton_A);
    if (chat && canDetect(a)) x = a.ui.hint(x, "Y", "Detect", HidNpadButton_Y);
    a.ui.hint(x, "B", "Back", HidNpadButton_B);
}
