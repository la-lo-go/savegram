#include <arpa/inet.h>  // before switch.h: nxlink.h needs struct in_addr
#include <curl/curl.h>
#include <switch.h>

#include <algorithm>
#include <cstdlib>
#include <ctime>

#include "app.hpp"

using namespace color;
using namespace list;

static const int INTERVALS[] = {-1, 0, 12, 24, 72, 168, 720};
static const u32 AUTO_DELAY_MS = 5000;

// ---------------------------------------------------------------- shared helpers (app.hpp)

void showToast(App& a, const std::string& msg, bool ok) {
    a.toast = msg, a.toastOk = ok, a.toastUntil = SDL_GetTicks() + 2500;
    printf("[%s] %s\n", ok ? "ok" : "error", msg.c_str());  // reaches the PC only under nxlink
}

std::string intervalLabel(int h) {
    switch (h) {
        case -1: return "Manual only";
        case 0: return "On app open";
        case 24: return "Daily";
        case 168: return "Weekly";
        default: return h % 24 ? "Every " + std::to_string(h) + " h" : "Every " + std::to_string(h / 24) + " days";
    }
}

void nextInterval(App& a, int dir) {
    const int n = sizeof INTERVALS / sizeof *INTERVALS;
    int i = std::find(INTERVALS, INTERVALS + n, a.cfg.intervalHours) - INTERVALS;
    a.cfg.intervalHours = INTERVALS[(i % n + dir + n) % n];  // an unknown value from the file starts at the top
    a.cfg.save();
}

static void closeSend(App& a) {
    a.pending.clear();
    a.autoUntil = 0;
}

void startJob(App& a, const std::string& title, Work work, Done onDone) {
    if (a.job) return;  // one job at a time: two buttons can come in the same frame
    closeSend(a);  // a bot command can start a job while the dialog is open: close it
    // No offline gate: with DNS blocking of Nintendo servers (common on Atmosphere) the system can say
    // "offline" while Telegram works. Offline, curl fails in about 1 s with a clear message.
    a.job = std::make_unique<Progress>();
    a.jobTitle = title;
    a.onDone = std::move(onDone);
    appletSetMediaPlaybackState(true);  // no auto-sleep while the job runs
    a.worker = std::thread([work = std::move(work), p = a.job.get()] {
        work(*p);
        p->done = true;
    });
}

static void drawWifiBars(Ui& ui, int x, u32 bars) {
    for (int i = 0; i < 3; i++) {
        int h = 6 + i * 5;
        ui.rect(x + i * 8, 51 - h, 5, h, i < int(bars) ? TEXT : LINE);
    }
}

// A rounded label in the header. extraW leaves space after the text. Returns the x after the chip.
static int chip(Ui& ui, int x, const std::string& label, SDL_Color c, int extraW = 0) {
    int w = std::min(ui.width(label, 20), 300) + extraW + 36;  // a long bot name ends with "..."
    ui.rect(x, 26, w, 34, CARD, 17);
    ui.text(label, x + 18, 32, 20, c, 300);
    return x + w + 12;
}

static int drawBot(App& a, int x) {
    switch (a.bot.state.load()) {
        case BotStatus::Unset: return chip(a.ui, x, "No bot", BAD);
        case BotStatus::Checking: return chip(a.ui, x, "Bot: checking...", SUB);
        case BotStatus::Online: return chip(a.ui, x, "Bot online", OK);
        case BotStatus::BadToken: return chip(a.ui, x, "Bot: wrong token", BAD);
        default: return chip(a.ui, x, "Bot offline", BAD);
    }
}

void drawNetwork(App& a, int x) {
    const NetStatus& n = a.net;
    x += 24;
    if (n.available) {  // no nifm: show nothing rather than a false "No internet"
        bool wifi = n.online && n.type == NifmInternetConnectionType_WiFi;
        const char* label = !n.online ? "No internet" : wifi ? "Wi-Fi" : "Wired";
        int barsX = x + 18 + a.ui.width(label, 20) + 8;  // after the text, in the extra space of the chip
        x = chip(a.ui, x, label, n.online ? TEXT : BAD, wifi ? 30 : 0);
        if (wifi) drawWifiBars(a.ui, barsX, n.wifiBars);
    }
    drawBot(a, x);
}

// Saves the chat that the bot found (a /start message to the bot, or the Detect button).
// Shows the error when Detect finds nothing.
static void takeFoundChat(App& a) {
    std::string note = a.bot.takeNotice();
    if (!note.empty()) showToast(a, note, false);
    if (a.job) return;  // a job reads the config on its thread: the chat waits until the job ends
    BotStatus::FoundChat f = a.bot.takeChat();
    // An automatic find fills an empty chat ID. Only the Detect button replaces a chat ID that is set.
    if (f.id.empty() || (!f.asked && !a.cfg.chatId.empty())) return;
    a.cfg.chatId = f.id;
    a.chatsFound++;
    bool saved = a.cfg.save();
    std::string who = f.who.empty() ? f.id : f.who + " (" + f.id + ")";
    showToast(a, saved ? "Chat found: " + who + ". Press Test bot to check." : "Could not save to SD card", saved);
}

static void refreshNet(App& a) {
    a.bot.update(a.cfg.token, a.cfg.chatId);
    takeFoundChat(a);
    runBotCommands(a);
    if (SDL_GetTicks() < a.nextNetCheck) return;
    a.net.refresh();
    a.nextNetCheck = SDL_GetTicks() + 1000;
}

static void pollJob(App& a) {
    if (!a.job || !a.job->done) return;
    a.worker.join();
    appletSetMediaPlaybackState(false);
    showToast(a, a.job->getText(), a.job->ok);
    if (a.onDone) a.onDone(a, *a.job);
    a.job.reset();
}

// ---------------------------------------------------------------- saves screen

std::string fmtTime(time_t t) {
    if (!t) return "Never";
    char b[32];
    strftime(b, sizeof b, "%d/%m/%Y %H:%M", localtime(&t));
    return b;
}

static bool isSelected(const App& a, int i) { return a.cfg.selected.count(a.saves[i].key()); }

std::vector<const SaveEntry*> selection(const App& a) {
    std::vector<const SaveEntry*> v;
    for (size_t i = 0; i < a.saves.size(); i++)
        if (isSelected(a, i)) v.push_back(&a.saves[i]);
    return v;
}

// Shows a toast and returns false when a send cannot start.
static bool canSend(App& a, const std::vector<const SaveEntry*>& items) {
    if (!a.cfg.ready()) showToast(a, "Set up the bot in Settings [-]", false);
    else if (items.empty()) showToast(a, "No saves marked", false);
    else return true;
    return false;
}

void askSend(App& a, std::vector<const SaveEntry*> items, bool full) {
    if (!canSend(a, items)) return;
    a.pending = std::move(items);
    a.pendingFull = full;
}

void startBackup(App& a, std::vector<const SaveEntry*> items, bool full, bool fromChat) {
    if (!canSend(a, items)) return;
    startJob(
        a, "Backup", [&cfg = a.cfg, items](Progress& p) { sendBackup(cfg, items, p); },
        [full, fromChat](App& a, Progress& p) {
            // A partial send does not count: the next start retries the failed saves.
            if (full && p.ok && !p.partial) a.cfg.lastSent = time(nullptr), a.cfg.save();
            if (fromChat && !p.ok) a.bot.say(p.getText());  // the user is in Telegram: tell the error there
        });
}

static void toggleAll(App& a) {
    bool all = selection(a).size() == a.saves.size();
    for (const auto& e : a.saves) all ? (void)a.cfg.selected.erase(e.key()) : (void)a.cfg.selected.insert(e.key());
    a.cfg.save();
}

static void toggleCurrent(App& a) {
    if (a.saves.empty()) return;
    std::string k = a.saves[a.cursor].key();
    a.cfg.selected.count(k) ? (void)a.cfg.selected.erase(k) : (void)a.cfg.selected.insert(k);
    a.cfg.save();
}

u64 navStep(u64 down, u64 held) {
    static int repeat = 0;
    const u64 nav = HidNpadButton_AnyUp | HidNpadButton_AnyDown | HidNpadButton_AnyLeft | HidNpadButton_AnyRight;
    repeat = (held & nav) ? repeat + 1 : 0;
    if (down & nav) return down & nav;  // a new press (also from touch or the test link, which are not held)
    return repeat > 20 && repeat % 4 == 0 ? held & nav : 0;
}

static void moveCursor(App& a, u64 down, u64 held) {
    u64 k = navStep(down, held);
    if (!k || a.saves.empty()) return;
    int d = (k & HidNpadButton_AnyUp) ? -1 : (k & HidNpadButton_AnyDown) ? 1
          : (k & HidNpadButton_AnyLeft) ? -ROWS : ROWS;
    a.cursor = std::clamp(a.cursor + d, 0, int(a.saves.size()) - 1);
    a.scroll = std::clamp(a.scroll, a.cursor - ROWS + 1, a.cursor);
}

// ---------------------------------------------------------------- touch

struct Touch {
    bool active = false, dragged = false;
    bool waitRelease = false;  // ignore the finger until it is lifted (after the system keyboard)
    int x0 = 0, y0 = 0, x = 0, y = 0, scroll0 = 0;
    bool hasTarget = false;
    Ui::Hit target{};  // the area under the finger when it went down
    Screen screen = Screen::Saves;  // and its screen: two screens can have equal areas
};

void scrollList(int& scroll, int& cursor, int count, int s) {
    if (count == 0) return;
    scroll = std::clamp(s, 0, std::max(0, count - ROWS));
    cursor = std::clamp(cursor, scroll, std::min(scroll + ROWS, count) - 1);
}

// The scroll position of the list that a drag moves on this screen.
static int listScroll(const App& a) { return a.screen == Screen::Restore ? a.restore.scroll : a.scroll; }

static void scrollTo(App& a, int s) {
    if (a.screen == Screen::Restore) restoreScrollTo(a, s);
    else if (a.screen == Screen::Saves) scrollList(a.scroll, a.cursor, int(a.saves.size()), s);
}

static void touchDown(App& a, Touch& t, int x, int y) {
    const Ui::Hit* h = a.ui.find(x, y);
    t = Touch{true, false, false, x, y, x, y, listScroll(a), h != nullptr, h ? *h : Ui::Hit{}, a.screen};
}

// A dialog that blocks the screen under it: the send dialog (also the automatic one) or the Detect wait.
static bool dialogOpen(const App& a) { return !a.pending.empty() || a.bot.isDetecting(); }

static void touchMove(App& a, Touch& t, int x, int y) {
    if (!t.active) touchDown(a, t, x, y);
    t.x = x, t.y = y;
    if (std::abs(x - t.x0) > 20 || std::abs(y - t.y0) > 20) t.dragged = true;  // a drag is not a tap
    if (!t.dragged) return;
    if (!a.job && !a.menuOpen && !dialogOpen(a)) return scrollTo(a, t.scroll0 - (y - t.y0) / ROW_H);
    t.scroll0 = listScroll(a), t.y0 = y;  // no scroll now; a later scroll starts from here, with no jump
}

// Returns the key of the area that the finger tapped, when it is lifted. A drag scrolls the list.
static u64 touchInput(App& a, Touch& t) {
    HidTouchScreenState st{};
    bool touching = hidGetTouchScreenStates(&st, 1) && st.count > 0;
    if (t.waitRelease) return t.waitRelease = touching, 0;
    if (touching) return touchMove(a, t, st.touches[0].x, st.touches[0].y), 0;
    if (!t.active) return 0;
    t.active = false;
    return t.dragged || !t.hasTarget || t.screen != a.screen ? 0 : a.ui.tap(t.x, t.y, t.target);
}

// ---------------------------------------------------------------- input

static void savesInput(App& a, u64 down, u64 held) {
    moveCursor(a, down, held);
    if (down & HidNpadButton_A) toggleCurrent(a);
    if (down & HidNpadButton_Y) toggleAll(a);
    if (down & HidNpadButton_X) openMenu(a);
    if (down & HidNpadButton_Plus) askSend(a, selection(a), true);
    if (down & HidNpadButton_Minus) a.screen = Screen::Settings;
}

// A sends. B only closes: after an automatic backup, last_sent stays, so the backup is due again at the next start.
static void confirmInput(App& a, u64 down) {
    if (!(down & (HidNpadButton_A | HidNpadButton_B))) return;
    std::vector<const SaveEntry*> items = std::move(a.pending);
    bool full = a.pendingFull;
    closeSend(a);
    if (down & HidNpadButton_A) startBackup(a, std::move(items), full);
}

// The automatic backup sends when its countdown ends.
static void tickAuto(App& a) {
    if (a.autoUntil && !a.pending.empty() && SDL_TICKS_PASSED(SDL_GetTicks(), a.autoUntil)) confirmInput(a, HidNpadButton_A);
}

static void handleInput(App& a, u64 down, u64 held) {
    if (a.job) {
        if (down & HidNpadButton_B) a.job->tryCancel();
        return;
    }
    if (a.bot.isDetecting()) {
        if (down & HidNpadButton_B) a.bot.cancelDetect();
    } else if (!a.pending.empty()) confirmInput(a, down);
    else if (a.menuOpen) menuInput(a, down, held);
    else if (a.screen == Screen::Settings) settingsInput(a, down, held);
    else if (a.screen == Screen::Restore) restoreInput(a, down, held);
    else if (a.screen == Screen::Phone) phoneInput(a, down);
    else savesInput(a, down, held);
}

static void drawHeader(App& a) {
    const int gap = 12, titleY = 20, titleSize = 40;
    int x = 40;
    if (a.ui.logo) {
        SDL_Rect dst{40, 0, 0, 0};
        SDL_QueryTexture(a.ui.logo, nullptr, nullptr, &dst.w, &dst.h);
        dst.y = titleY + a.ui.ascent(titleSize) - dst.h;  // the logo bottom is on the title baseline
        SDL_RenderCopy(a.ui.r, a.ui.logo, nullptr, &dst);
        x += dst.w + gap;
    }
    drawNetwork(a, x + a.ui.text("SaveGram", x, titleY, titleSize, TEXT));
    if (!a.cfg.ready()) a.ui.text("Bot not set up: press [-] to open Settings", 40, 70, 20, BAD);
    else a.ui.text(std::to_string(a.saves.size()) + " saves  |  " + std::to_string(selection(a).size()) +
                       " marked", 40, 70, 20, SUB);
    a.ui.text("Send mode: " + intervalLabel(a.cfg.intervalHours), 1240, 26, 22, TEXT, 0, Align::Right);
    a.ui.text("Last sent: " + fmtTime(a.cfg.lastSent), 1240, 60, 20, SUB, 0, Align::Right);
    a.ui.rect(40, 104, 1200, 1, LINE);
}

static void drawCheck(Ui& ui, int x, int y, bool on) {
    ui.rect(x, y, 32, 32, on ? ACCENT : LINE, 8);
    if (!on) return ui.rect(x + 3, y + 3, 26, 26, CARD, 6);
    SDL_SetRenderDrawColor(ui.r, 255, 255, 255, 255);
    for (int t = -1; t <= 1; t++) {  // 3 px thick tick
        SDL_RenderDrawLine(ui.r, x + 8, y + 16 + t, x + 14, y + 22 + t);
        SDL_RenderDrawLine(ui.r, x + 14, y + 22 + t, x + 24, y + 10 + t);
    }
}

static void drawRow(App& a, int i, int y) {
    const SaveEntry& e = a.saves[i];
    bool hi = i == a.cursor;
    a.ui.rect(40, y, 1190, 68, hi ? CARD_HI : CARD, 12);
    a.ui.hit({40, y, 1190, 68}, HidNpadButton_A, &a.cursor, i);  // tap a row: select and mark it
    SDL_Rect icon{58, y + 6, 56, 56};
    if (a.icons[i]) SDL_RenderCopy(a.ui.r, a.icons[i], nullptr, &icon);
    else a.ui.rect(icon.x, icon.y, 56, 56, LINE, 8);
    a.ui.text(e.name, 130, y + 9, 26, TEXT, 980);
    a.ui.text(e.saved ? e.user + "  |  Saved " + fmtTime(e.saved) : e.user, 130, y + 41, 19, SUB, 980);
    drawCheck(a.ui, 1176, y + 18, isSelected(a, i));
}

static void drawList(App& a) {
    if (a.saves.empty()) {
        a.ui.text("No saves found", 640, 360, 26, SUB, 0, Align::Center);
        return;
    }
    for (int i = a.scroll; i < std::min<int>(a.saves.size(), a.scroll + ROWS); i++)
        drawRow(a, i, LIST_Y + (i - a.scroll) * ROW_H);
    if (int(a.saves.size()) <= ROWS) return;
    int trackH = ROWS * ROW_H - 8, barH = std::max(40, trackH * ROWS / int(a.saves.size()));
    int barY = LIST_Y + (trackH - barH) * a.scroll / (int(a.saves.size()) - ROWS);
    a.ui.rect(1236, LIST_Y, 4, trackH, CARD, 2);
    a.ui.rect(1236, barY, 4, barH, SUB, 2);
}

static void drawSaves(App& a) {
    drawHeader(a);
    drawList(a);
    a.ui.rect(40, 660, 1200, 1, LINE);
    // The labels say what the button does now: Mark or Unmark.
    bool all = !a.saves.empty() && selection(a).size() == a.saves.size();
    bool marked = !a.saves.empty() && a.cfg.selected.count(a.saves[a.cursor].key());
    int x = a.ui.hint(40, "A", marked ? "Unmark" : "Mark", HidNpadButton_A);
    x = a.ui.hint(x, "Y", all ? "Unmark all" : "Mark all", HidNpadButton_Y);
    if (!a.saves.empty()) x = a.ui.hint(x, "X", "More", HidNpadButton_X);
    x = a.ui.hint(x, "+", "Send marked", HidNpadButton_Plus);
    a.ui.hint(x, "-", "Settings", HidNpadButton_Minus);
}

// ---------------------------------------------------------------- overlays and loop

static void drawToast(App& a) {
    if (SDL_GetTicks() >= a.toastUntil) return;
    const int y = 666, w = std::clamp(a.ui.width(a.toast, 22) + 60, 700, 1100), x = (1280 - w) / 2;  // in the footer band
    a.ui.rect(x, y, w, 48, a.toastOk ? OK : BAD, 24);
    a.ui.text(a.toast, 640, y + 11, 22, TEXT, w - 40, Align::Center);
    bool restoreDialog = a.screen == Screen::Restore && a.restore.step >= RestoreState::Confirm;
    // A tap on the toast does nothing, also over the hints. In the menu and in the dialogs,
    // the area under the toast gets the tap.
    if (!a.menuOpen && !dialogOpen(a) && !restoreDialog) a.ui.hit({x, y, w, 48}, 0);
}

void drawDialog(App& a, const std::string& title, const std::vector<std::string>& lines, const std::string& aLabel,
                const std::string& bLabel) {
    const int LINE_H = 34, W = 800;
    int n = int(lines.size());
    int h = 80 + n * LINE_H + 72, x = (1280 - W) / 2, y = (660 - h) / 2;  // 72 px: the gap and the buttons
    a.ui.rect(0, 0, 1280, 720, SHADE);
    a.ui.hit({0, 0, 1280, 720}, HidNpadButton_B);  // a tap outside the dialog cancels
    a.ui.rect(x, y, W, h, CARD, 18);
    a.ui.hit({x, y, W, h}, 0);  // a tap on the dialog itself does nothing
    a.ui.text(title, x + 32, y + 18, 30, TEXT, W - 64);
    for (int i = 0; i < n; i++) a.ui.text(lines[i], x + 32, y + 80 + i * LINE_H, 22, SUB, W - 64);
    a.ui.rect(0, 661, 1280, 59, BG);  // hides the legend of the screen under the dialog
    int lx = x + 32, by = y + h - 52;
    if (!aLabel.empty()) lx = a.ui.hint(lx, "A", aLabel, HidNpadButton_A, by);
    if (!bLabel.empty()) a.ui.hint(lx, "B", bLabel, HidNpadButton_B, by);
}

// The "Send?" dialog: the title, up to 6 saves and the A / B buttons. After an app start it counts down to the send.
static void drawConfirm(App& a) {
    const int MAX_LINES = 6;
    int n = int(a.pending.size()), shown = std::min(n, MAX_LINES);
    std::vector<std::string> lines;
    for (int i = 0; i < shown; i++) {
        const SaveEntry& e = *a.pending[i];
        lines.push_back((e.name.empty() ? "this game" : e.name) + " - " + (e.user.empty() ? "this user" : e.user));
    }
    if (n > shown) lines.push_back("and " + std::to_string(n - shown) + " more");
    if (a.autoUntil) {
        int left = std::max(0, int(a.autoUntil - SDL_GetTicks()) + 999) / 1000;  // the u32 difference wraps when the time is over
        return drawDialog(a, "Automatic backup in " + std::to_string(left) + " s", lines, "Send now", "Cancel");
    }
    drawDialog(a, n == 1 ? "Send 1 save?" : "Send " + std::to_string(n) + " saves?", lines, "Send", "Cancel");
}

// The wait of Detect: the user sends /start to the bot, and the bot finds the chat.
static void drawDetectWait(App& a) {
    int left = a.bot.detectLeft();
    drawDialog(a, "Looking for your chat",
               {"Send /start to @" + a.bot.name() + " in Telegram", left ? "Time left: " + std::to_string(left) + " s" : "Checking..."}, "",
               "Cancel");
}

static void drawJob(App& a) {
    a.ui.rect(0, 0, 1280, 720, SHADE);
    a.ui.rect(320, 250, 640, 220, CARD, 18);
    a.ui.text(a.jobTitle, 360, 280, 30, TEXT);
    a.ui.text(a.job->getText(), 360, 330, 22, SUB, 560);
    a.ui.rect(360, 378, 560, 12, LINE, 6);
    int w = int(560 * std::clamp(a.job->frac.load(), 0.f, 1.f));
    if (w >= 12) a.ui.rect(360, 378, w, 12, ACCENT, 6);
    a.ui.hit({0, 0, 1280, 720}, 0);  // the dialog covers the screen: taps behind it do nothing
    if (a.job->noCancel) {  // no B: a cancel is not safe now
        a.ui.text("Do not turn off the console", 360, 418, 21, BAD);
        return;
    }
    a.ui.hit({340, 400, 240, 62}, HidNpadButton_B);
    a.ui.rect(360, 416, 30, 30, TEXT, 15);
    a.ui.text("B", 375, 419, 20, BG, 0, Align::Center);
    a.ui.text(a.job->cancel ? "Cancelling..." : "Cancel", 400, 418, 21, SUB);
}

static void draw(App& a) {
    a.ui.clear();
    if (a.screen == Screen::Settings) drawSettings(a);
    else if (a.screen == Screen::Restore) drawRestore(a);
    else if (a.screen == Screen::Phone) drawPhone(a);
    else drawSaves(a);
    if (a.menuOpen) drawMenu(a);
    if (!a.pending.empty()) drawConfirm(a);
    if (a.bot.isDetecting()) drawDetectWait(a);
    drawToast(a);
    if (a.job) drawJob(a);
    a.dev.sendShot(a.ui.r);
    a.ui.present();
}

// Opens the countdown dialog when an automatic backup is due. It sends after 5 s, or at once with A.
// If the user cancels, or the send fails (offline), last_sent does not change: it is due again at the next start.
static void autoBackup(App& a) {
    time_t now = time(nullptr);  // a last_sent in the future means the clock changed: send
    bool due = a.cfg.intervalHours >= 0 && (now < a.cfg.lastSent || now - a.cfg.lastSent >= a.cfg.intervalHours * 3600LL);
    if (!due) return;
    askSend(a, selection(a), true);
    if (!a.pending.empty()) a.autoUntil = SDL_GetTicks() + AUTO_DELAY_MS;
}

static void load(App& a) {
    a.ui.clear();
    a.ui.text("Searching saves...", 640, 340, 28, SUB, 0, Align::Center);
    a.ui.present();
    bool firstStart = a.cfg.load();
    a.saves = scanSaves();
    if (firstStart) {  // all saves start marked
        for (const auto& e : a.saves) a.cfg.selected.insert(e.key());
        a.cfg.save();
    }
    printf("SaveGram: %zu saves, config %s\n", a.saves.size(), a.cfg.ready() ? "ready" : "not ready");
    for (auto& e : a.saves) {
        a.icons.push_back(a.ui.image(e.icon));
        e.icon.clear();
        e.icon.shrink_to_fit();
    }
    if (!a.cfg.ready()) {  // first start: open the setup; the bot finds the chat when only the token is set
        a.screen = Screen::Settings;
        a.setup = true;
        return;
    }
    autoBackup(a);
}

static int nxlinkSock = -1;  // the log socket to the PC when nxlink started the app

// Started with nxlink: say on screen if the log reaches the PC, because a failure is silent.
static void showNxlink(App& a) {
    if (!__nxlink_host.s_addr) return;
    std::string pc = std::string(inet_ntoa(__nxlink_host)) + ":28771";
    showToast(a, nxlinkSock >= 0 ? "Log goes to " + pc : "Log: cannot reach " + pc, nxlinkSock >= 0);
}

static void run(App& a) {
    padConfigureInput(1, HidNpadStyleSet_NpadStandard);
    PadState pad;
    padInitializeDefault(&pad);
    hidInitializeTouchScreen();
    Touch touch;
    restoreCleanup();  // a restore that the app did not finish can leave its temporary ZIP
    load(a);
    showNxlink(a);
    while (appletMainLoop()) {
        if (a.resyncPad) {  // after the system keyboard: + confirms it, and a finger may still be down
            padUpdate(&pad);
            touch = Touch{};
            touch.waitRelease = true;
            a.resyncPad = false;
        }
        padUpdate(&pad);
        u64 down = padGetButtonsDown(&pad) | touchInput(a, touch) | a.dev.poll(a.ui);
        handleInput(a, down, padGetButtons(&pad));
        tickAuto(a);
        pollJob(a);
        a.web.poll(a);
        refreshNet(a);
        draw(a);
    }
    if (a.job) a.job->tryCancel();  // a restore that wrote to the save refuses it and finishes
    if (a.worker.joinable()) a.worker.join();
    a.bot.stop();
    a.web.stop();
    for (SDL_Texture* t : a.icons)
        if (t) SDL_DestroyTexture(t);
}

int main() {
    socketInitializeDefault();
    romfsInit();
    nxlinkSock = __nxlink_host.s_addr ? nxlinkStdio() : -1;  // started with nxlink: stdout goes to the PC
    setvbuf(stdout, nullptr, _IOLBF, 0);  // a socket is not a terminal: send each line at once
    bool nifmOk = R_SUCCEEDED(nifmInitialize(NifmServiceType_User));
    nsInitialize();
    accountInitialize(AccountServiceType_Administrator);  // Application cannot read profiles from homebrew
    plInitialize(PlServiceType_User);
    curl_global_init(CURL_GLOBAL_DEFAULT);
    App a;
    a.net.available = nifmOk;
    a.dev.sock = nxlinkSock;
    if (a.ui.init()) run(a);
    a.ui.quit();

    curl_global_cleanup();
    plExit();
    accountExit();
    nsExit();
    if (nifmOk) nifmExit();
    if (nxlinkSock >= 0) close(nxlinkSock);
    socketExit();
    romfsExit();
    return 0;
}
