#include "app.hpp"

// Telegram limits a message to 4096 characters. A line is much shorter than the gap.
static const size_t MESSAGE_MAX = 4000;

static const char* BUSY = "SaveGram is busy. Try again later.";
static const char* HELP =
    "Commands:\n"
    "/backup - send the marked saves\n"
    "/backup_all - send all saves\n"
    "/list - list the games and save dates\n"
    "/status - show the send mode and the last send\n"
    "/help - show the commands\n"
    "\n"
    "SaveGram must be open on the Switch to run a command.";

// Sends the lines as one message, or as more messages when the text is too long.
static void sayLines(App& a, const std::vector<std::string>& lines) {
    std::string text;
    for (const std::string& line : lines) {
        if (!text.empty() && text.size() + line.size() + 1 > MESSAGE_MAX) {
            a.bot.say(text);
            text.clear();
        }
        text += (text.empty() ? "" : "\n") + line;
    }
    a.bot.say(text);
}

static void cmdBackup(App& a, bool all) {
    if (a.job) return a.bot.say(BUSY);
    std::vector<const SaveEntry*> items;
    if (!all) items = selection(a);
    for (size_t i = 0; all && i < a.saves.size(); i++) items.push_back(&a.saves[i]);
    if (items.empty()) return a.bot.say(all ? "No saves found." : "No saves are marked.");
    startBackup(a, items, !all, true);
}

static void cmdList(App& a) {
    std::vector<std::string> lines;
    for (const SaveEntry& e : a.saves)
        lines.push_back(e.name + " - " + e.user + " - " + (e.saved ? "saved " + fmtTime(e.saved) : "no save date"));
    if (lines.empty()) lines.push_back("No saves found.");
    sayLines(a, lines);
}

static void cmdStatus(App& a) {
    a.bot.say("Send mode: " + intervalLabel(a.cfg.intervalHours) + "\nLast sent: " + fmtTime(a.cfg.lastSent) +
              "\nMarked saves: " + std::to_string(selection(a).size()));
}

static void runCommand(App& a, const std::string& name) {
    if (name == "backup") cmdBackup(a, false);
    else if (name == "backup_all") cmdBackup(a, true);
    else if (name == "list") cmdList(a);
    else if (name == "status") cmdStatus(a);
    else if (name == "help" || name == "start") a.bot.say(HELP);
    else a.bot.say("Unknown command. Send /help.");
}

void runBotCommands(App& a) {
    for (const std::string& name : a.bot.takeCommands()) runCommand(a, name);
}
