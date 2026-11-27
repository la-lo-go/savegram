#include <algorithm>

#include "app.hpp"

using namespace color;

// One entry of the "More" menu: a label and the action that runs when the user selects it.
struct MenuItem {
    std::string label;
    std::function<void(App&)> run;
};

static const int PANEL_W = 800, ROW_H = 64, TITLE_H = 72, PAD = 16;

static bool sameGame(const SaveEntry& x, const SaveEntry& y) { return x.appId == y.appId; }
static bool sameUser(const SaveEntry& x, const SaveEntry& y) {
    return x.uid.uid[0] == y.uid.uid[0] && x.uid.uid[1] == y.uid.uid[1];
}

// Marks the saves that match the highlighted save.
static void mark(App& a, bool (*same)(const SaveEntry&, const SaveEntry&)) {
    const SaveEntry ref = a.saves[a.cursor];
    for (const auto& e : a.saves)
        if (same(e, ref)) a.cfg.selected.insert(e.key());
    bool saved = a.cfg.save();
    size_t n = std::count_if(a.saves.begin(), a.saves.end(), [&a](const SaveEntry& e) { return a.cfg.selected.count(e.key()); });
    showToast(a, saved ? std::to_string(n) + (n == 1 ? " save marked" : " saves marked") : "Could not save to SD card", saved);
}

static std::string gameName(const SaveEntry& e) { return e.name.empty() ? "this game" : e.name; }
static std::string userName(const SaveEntry& e) { return e.user.empty() ? "this user" : e.user; }

static std::vector<MenuItem> menuItems(const App& a) {
    std::vector<MenuItem> v;
    const SaveEntry& e = a.saves[a.cursor];
    std::string game = gameName(e), user = userName(e);
    v.push_back({"Send this save", [](App& a) { askSend(a, {&a.saves[a.cursor]}, false); }});
    v.push_back({"Mark all saves of " + game, [](App& a) { mark(a, sameGame); }});
    v.push_back({"Mark all saves of " + user, [](App& a) { mark(a, sameUser); }});
    v.push_back({"Restore this save from Telegram", [](App& a) { openRestore(a); }});
    return v;
}

void openMenu(App& a) {
    if (a.saves.empty()) return;  // every item works on the highlighted save
    a.menuOpen = true;
    a.menuCursor = 0;
}

void menuInput(App& a, u64 down, u64 held) {
    auto items = menuItems(a);
    if (down & (HidNpadButton_B | HidNpadButton_X)) a.menuOpen = false;
    u64 k = navStep(down, held);
    int d = (k & HidNpadButton_AnyUp) ? -1 : (k & HidNpadButton_AnyDown) ? 1 : 0;
    a.menuCursor = std::clamp(a.menuCursor + d, 0, int(items.size()) - 1);
    if (!(down & HidNpadButton_A) || !a.menuOpen) return;
    a.menuOpen = false;
    items[a.menuCursor].run(a);
}

void drawMenu(App& a) {
    auto items = menuItems(a);
    int h = TITLE_H + int(items.size()) * ROW_H + PAD, x = (1280 - PANEL_W) / 2, y = (660 - h) / 2;
    a.ui.rect(0, 0, 1280, 720, SHADE);
    a.ui.hit({0, 0, 1280, 720}, HidNpadButton_B);  // a tap outside the panel closes the menu
    a.ui.rect(x, y, PANEL_W, h, CARD, 18);
    a.ui.hit({x, y, PANEL_W, h}, 0);  // a tap on the panel itself does nothing
    const SaveEntry& e = a.saves[a.cursor];
    a.ui.text(gameName(e) + " - " + userName(e), x + 32, y + 18, 30, TEXT, PANEL_W - 64);
    for (int i = 0; i < int(items.size()); i++) {
        int ry = y + TITLE_H + i * ROW_H;
        bool hi = i == a.menuCursor;
        a.ui.rect(x + PAD, ry, PANEL_W - 2 * PAD, ROW_H - 8, hi ? CARD_HI : CARD, 12);
        a.ui.hit({x + PAD, ry, PANEL_W - 2 * PAD, ROW_H - 8}, HidNpadButton_A, &a.menuCursor, i);
        a.ui.text(items[i].label, x + 48, ry + 13, 24, TEXT, PANEL_W - 96);
    }
    a.ui.rect(0, 661, 1280, 59, BG);  // replaces the legend of the saves screen
    int lx = a.ui.hint(40, "A", "Select", HidNpadButton_A);
    a.ui.hint(lx, "B", "Close", HidNpadButton_B);
}
