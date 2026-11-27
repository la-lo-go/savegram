#include <algorithm>
#include <cstdio>

#include "app.hpp"
#include "restore.hpp"
#include "restoreplan.hpp"
#include "unzip.hpp"

using namespace color;
using namespace list;

static const int TEXT_W = 700;

struct Row {
    std::string title, sub;
    bool bad;  // the sub text is an error
};

static std::string fmtSize(long long bytes) {
    char b[32];
    if (bytes >= 1024 * 1024) snprintf(b, sizeof b, "%.1f MB", bytes / 1048576.0);
    else snprintf(b, sizeof b, "%lld KB", (bytes + 1023) / 1024);
    return bytes <= 0 ? "unknown size" : b;
}

static std::string withoutSlash(std::string s) {
    if (!s.empty() && s.back() == '/') s.pop_back();
    return s;
}

// Splits text into lines that fit maxW. A word that is too long stays in one line (the text drawing cuts it).
static std::vector<std::string> wrap(Ui& ui, const std::string& text, int size, int maxW) {
    std::vector<std::string> lines;
    std::string line;
    for (size_t pos = 0; pos < text.size();) {
        size_t end = std::min(text.find(' ', pos), text.size());
        std::string word = text.substr(pos, end - pos), next = line.empty() ? word : line + " " + word;
        if (!line.empty() && ui.width(next, size) > maxW) lines.push_back(line), next = word;
        line = next;
        pos = end + 1;
    }
    if (!line.empty()) lines.push_back(line);
    return lines;
}

// ---------------------------------------------------------------- steps

static void showResult(App& a, bool ok, const std::string& text) {
    RestoreState& r = a.restore;
    remove(RESTORE_ZIP);
    r.step = RestoreState::Result;
    r.result = text, r.resultOk = ok;
}

// Counts the files of the chosen folder, then asks for the confirm.
static void summarize(App& a) {
    RestoreState& r = a.restore;
    ZipReader z;
    RestorePlan plan;
    std::string err = z.open(RESTORE_ZIP) ? buildPlan(z.entries(), r.folder, plan) : z.error();
    if (err.empty() && plan.files.empty()) err = "the ZIP has no files for this save";
    if (!err.empty()) return showResult(a, false, "Cannot use this ZIP: " + err + ". The save was not changed.");
    r.fileCount = plan.files.size(), r.bytes = plan.bytes;
    r.step = RestoreState::Confirm;
}

// After the download: a multi-save ZIP needs a folder; any other ZIP is one save at its root.
static void inspect(App& a, Progress& p) {
    RestoreState& r = a.restore;
    if (!p.ok) return;  // the toast has the error
    ZipReader z;
    if (!z.open(RESTORE_ZIP)) return showResult(a, false, "Cannot use this ZIP: " + z.error());
    r.folders = multiFolders(z.entries());
    r.folder = "";
    if (r.folders.empty()) return summarize(a);
    r.step = RestoreState::Folders;
    r.cursor = int(pickFolder(r.folders, saveFolderName(r.target.name, r.target.user)));
    r.scroll = std::clamp(r.scroll, r.cursor - ROWS + 1, r.cursor);
}

static void download(App& a) {
    RestoreState& r = a.restore;
    if (r.docs.empty()) return;
    const TgDocument d = r.docs[r.cursor];
    if (d.size > RESTORE_MAX_DOWNLOAD)
        return showToast(a, "This file is over 20 MB. A bot cannot download it (Telegram limit).", false);
    r.zipName = d.fileName;
    startJob(a, "Download", [token = a.cfg.token, d](Progress& p) { restoreDownload(token, d, p); }, inspect);
}

// After a restore, the save has a new date: read it again for the saves list.
static void refreshSaved(App& a) {
    for (SaveEntry& s : a.saves)
        if (s.key() == a.restore.target.key()) s.saved = readSaveTime(s.saveId);
}

static void startRestore(App& a) {
    RestoreState& r = a.restore;
    startJob(
        a, "Restore", [t = r.target, folder = r.folder](Progress& p) { restoreSave(t, folder, p); },
        [](App& a, Progress& p) {
            if (p.ok) refreshSaved(a);
            showResult(a, p.ok, p.getText());
        });
}

static void back(App& a) {
    RestoreState& r = a.restore;
    remove(RESTORE_ZIP);
    r.cursor = r.scroll = 0;
    if (r.step == RestoreState::Files || r.step == RestoreState::Result) a.screen = Screen::Saves;
    else r.step = RestoreState::Files;
}

static void accept(App& a) {
    RestoreState& r = a.restore;
    switch (r.step) {
        case RestoreState::Files: return download(a);
        case RestoreState::Folders:
            r.folder = r.folders[r.cursor];
            return summarize(a);
        case RestoreState::Confirm: return startRestore(a);
        default: return back(a);
    }
}

// ---------------------------------------------------------------- list

static std::vector<Row> rows(const RestoreState& r) {
    std::vector<Row> v;
    if (r.step == RestoreState::Folders)
        for (const std::string& f : r.folders) v.push_back({withoutSlash(f), "", false});
    if (r.step != RestoreState::Files) return v;
    for (const TgDocument& d : r.docs) {
        bool big = d.size > RESTORE_MAX_DOWNLOAD;
        v.push_back({d.fileName, fmtTime(d.date) + "  |  " + fmtSize(d.size) + (big ? "  |  over 20 MB" : ""), big});
    }
    return v;
}

static void moveCursor(RestoreState& r, u64 down, u64 held) {
    int n = int(rows(r).size());
    u64 k = navStep(down, held);
    int d = (k & HidNpadButton_AnyUp) ? -1 : (k & HidNpadButton_AnyDown) ? 1 : 0;
    r.cursor = std::clamp(r.cursor + d, 0, std::max(0, n - 1));
    r.scroll = std::clamp(r.scroll, r.cursor - ROWS + 1, r.cursor);
}

void restoreScrollTo(App& a, int s) {
    RestoreState& r = a.restore;
    scrollList(r.scroll, r.cursor, int(rows(r).size()), s);
}

void openRestore(App& a) {
    if (!a.cfg.ready()) return showToast(a, "Set up the bot in Settings [-]", false);
    a.restore = RestoreState{};
    a.restore.target = a.saves[a.cursor];
    a.screen = Screen::Restore;
}

// The list changes while the user waits. The cursor stays on the same document (the same file ID).
static void refreshDocs(RestoreState& r, const std::vector<TgDocument>& fresh) {
    std::string id = r.cursor < int(r.docs.size()) ? r.docs[r.cursor].fileId : "";
    r.docs.clear();
    for (const TgDocument& d : fresh)
        if (hasZipExtension(d.fileName)) r.docs.push_back(d);
    auto it = std::find_if(r.docs.begin(), r.docs.end(), [&](const TgDocument& d) { return d.fileId == id; });
    if (it != r.docs.end()) r.cursor = int(it - r.docs.begin());
    r.cursor = std::clamp(r.cursor, 0, std::max(0, int(r.docs.size()) - 1));
    r.scroll = std::clamp(r.scroll, r.cursor - ROWS + 1, r.cursor);
}

void restoreInput(App& a, u64 down, u64 held) {
    RestoreState& r = a.restore;
    if (r.step == RestoreState::Files) refreshDocs(r, a.bot.documents());
    if (down & HidNpadButton_B) return back(a);
    moveCursor(r, down, held);
    if (down & HidNpadButton_A) accept(a);
}

// ---------------------------------------------------------------- draw

static void drawRow(App& a, const Row& row, int i, int y) {
    RestoreState& r = a.restore;
    bool hi = i == r.cursor;
    a.ui.rect(40, y, 1190, 68, hi ? CARD_HI : CARD, 12);
    a.ui.hit({40, y, 1190, 68}, HidNpadButton_A, &r.cursor, i);
    a.ui.text(row.title, 70, row.sub.empty() ? y + 20 : y + 9, 26, TEXT, 1120);
    if (!row.sub.empty()) a.ui.text(row.sub, 70, y + 41, 19, row.bad ? BAD : SUB, 1120);
}

static void drawEmpty(App& a) {
    std::string bot = a.bot.state == BotStatus::Online ? "@" + a.bot.name() : "your bot";
    std::string text = "Forward a SaveGram or JKSV ZIP to " + bot +
                       " in Telegram. It shows here in a few seconds. SaveGram must be open.";
    int y = 250;
    for (const std::string& line : wrap(a.ui, text, 24, 900)) a.ui.text(line, 640, y, 24, SUB, 0, Align::Center), y += 36;
}

static void drawList(App& a) {
    RestoreState& r = a.restore;
    std::vector<Row> v = rows(r);
    if (v.empty()) return r.step == RestoreState::Files ? drawEmpty(a) : void();
    for (int i = r.scroll; i < std::min<int>(v.size(), r.scroll + ROWS); i++) drawRow(a, v[i], i, LIST_Y + (i - r.scroll) * ROW_H);
}

static void drawLegend(App& a, const std::string& label) {
    a.ui.rect(40, 660, 1200, 1, LINE);
    int x = a.ui.hint(40, "A", label, HidNpadButton_A);
    a.ui.hint(x, "B", "Back", HidNpadButton_B);
}

static std::string zipLine(const RestoreState& r) {
    return "ZIP: " + r.zipName + (r.folder.empty() ? "" : " / " + withoutSlash(r.folder));
}

static void drawConfirm(App& a) {
    const RestoreState& r = a.restore;
    const SaveEntry& t = r.target;
    drawDialog(a, "Replace the save of " + (t.name.empty() ? "this game" : t.name) + " for " + (t.user.empty() ? "this user" : t.user) + "?",
               {zipLine(r), std::to_string(r.fileCount) + " files, " + fmtSize(r.bytes), "A copy of the current save goes to",
                "sdmc:/switch/SaveGram/restore-backup/"},
               "Restore", "Cancel");
}

static void drawResult(App& a) {
    const RestoreState& r = a.restore;
    drawDialog(a, r.resultOk ? "Restore done" : "Restore stopped", wrap(a.ui, r.result, 22, TEXT_W + 36), "Close", "");
}

void drawRestore(App& a) {
    const RestoreState& r = a.restore;
    a.ui.text("Restore from Telegram", 40, 20, 40, TEXT);
    std::string sub = r.step == RestoreState::Folders ? "Choose the save in the ZIP" : "Save to replace";
    a.ui.text(sub + ": " + r.target.name + "  |  " + r.target.user, 40, 70, 20, SUB, 1200);
    a.ui.rect(40, 104, 1200, 1, LINE);
    drawList(a);  // the confirm and result steps have no list
    if (r.step == RestoreState::Files) drawLegend(a, "Download");
    if (r.step == RestoreState::Folders) drawLegend(a, "Select");
    if (r.step == RestoreState::Confirm) drawConfirm(a);
    if (r.step == RestoreState::Result) drawResult(a);
}
