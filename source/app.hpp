#pragma once
#include <functional>
#include <memory>
#include <string>
#include <thread>
#include <vector>

#include "backup.hpp"
#include "bot.hpp"
#include "devlink.hpp"
#include "net.hpp"
#include "restore.hpp"
#include "ui.hpp"
#include "websetup.hpp"

enum class Screen { Saves, Settings, Restore, Phone };

// The list of the saves screen and of the restore screen: the top of the first row, the row step and the visible rows.
namespace list {
constexpr int LIST_Y = 116, ROW_H = 76, ROWS = 7;
}

struct App;
using Work = std::function<void(Progress&)>;           // runs on the worker thread
using Done = std::function<void(App&, Progress&)>;     // runs on the UI thread after the worker ends

struct App {
    Ui ui;
    Config cfg;
    Screen screen = Screen::Saves;
    std::vector<SaveEntry> saves;
    std::vector<SDL_Texture*> icons;
    int cursor = 0, scroll = 0, settingsCursor = 0;
    bool setup = false;      // first start: the settings screen is the setup, with "Save and continue"
    bool menuOpen = false;   // the "More" menu of the saves screen
    int menuCursor = 0;
    std::vector<const SaveEntry*> pending;  // the saves in the open "Send?" dialog; empty when it is closed
    bool pendingFull = false;               // the dialog sends the marked saves: a success sets "Last sent"
    u32 autoUntil = 0;  // SDL ticks: the dialog is the automatic backup and it sends at this time; 0 for a normal dialog
    bool resyncPad = false;  // set after the system keyboard: its buttons must not count as new presses
    std::string toast;
    bool toastOk = true;
    u32 toastUntil = 0;
    RestoreState restore;  // the restore screen
    NetStatus net;
    BotStatus bot;
    WebSetup web;  // the phone setup server: it runs only while the phone screen is open
    unsigned chatsFound = 0;  // counts the chats that takeFoundChat saved: the phone page uses it to see a result
    DevLink dev;  // test commands and screenshots from the PC, only under nxlink
    u32 nextNetCheck = 0;  // SDL ticks of the next refresh
    std::unique_ptr<Progress> job;  // set while a background job runs; input is blocked then
    std::string jobTitle;
    Done onDone;
    std::thread worker;
};

void showToast(App& a, const std::string& msg, bool ok);
// Starts work on a worker thread. Does nothing when a job already runs.
void startJob(App& a, const std::string& title, Work work, Done onDone = nullptr);
std::string intervalLabel(int hours);
// Draws the connection chip in the header, right of a title that ends at x.
void drawNetwork(App& a, int x);
void nextInterval(App& a, int dir);
// The direction buttons to act on in this frame: a new press, or a held button that repeats.
u64 navStep(u64 down, u64 held);
// Scrolls a list of count rows to the row s. The cursor stays in the visible rows.
void scrollList(int& scroll, int& cursor, int count, int s);

// Saves screen helpers (main.cpp)
std::string fmtTime(time_t t);
std::vector<const SaveEntry*> selection(const App& a);  // the marked saves
// Opens the "Send?" dialog for items. Shows a toast instead when nothing can be sent.
void askSend(App& a, std::vector<const SaveEntry*> items, bool full);
// Starts a backup job. fromChat: a Telegram command started it, so an error also goes to the chat.
void startBackup(App& a, std::vector<const SaveEntry*> items, bool full, bool fromChat = false);

// Draws a dialog over the screen: a title, lines of text and the A and B buttons at the bottom of the dialog.
// An empty label hides its button. A tap outside the dialog acts as B.
void drawDialog(App& a, const std::string& title, const std::vector<std::string>& lines, const std::string& aLabel,
                const std::string& bLabel);

// Restore screen (restorescreen.cpp)
void openRestore(App& a);
void restoreInput(App& a, u64 down, u64 held);
// Scrolls the list of the restore screen (a drag). Does nothing in a step without a list, such as a dialog.
void restoreScrollTo(App& a, int s);
void drawRestore(App& a);

// Telegram commands (commands.cpp). Runs the commands that the bot took from the chat; call on the UI thread.
void runBotCommands(App& a);

// "More" menu (menu.cpp)
void openMenu(App& a);
void menuInput(App& a, u64 down, u64 held);
void drawMenu(App& a);

// Settings screen (settings.cpp)
void startDetectChat(App& a);
void settingsInput(App& a, u64 down, u64 held);
void drawSettings(App& a);
