#include "backup.hpp"

#include <dirent.h>
#include <sys/stat.h>

#include <algorithm>
#include <cstring>
#include <ctime>
#include <set>

#include "restoreplan.hpp"
#include "telegram.hpp"
#include "zip.hpp"

static const char* TMP_ZIP = "sdmc:/switch/SaveGram/upload.zip";
static const long TG_LIMIT = 50L * 1024 * 1024;  // Bot API upload limit
static const char* TOO_BIG = "The ZIP is over 50 MB, the Telegram limit. Mark fewer saves.";

std::string stamp(const char* fmt) {
    char b[32];
    time_t now = time(nullptr);
    strftime(b, sizeof b, fmt, localtime(&now));
    return b;
}

// "Game [User]/", with " (2)", " (3)"... when two saves give the same name.
static std::string folderName(const SaveEntry& e, std::set<std::string>& used) {
    std::string base = saveFolderName(e.name, e.user);
    base.pop_back();  // the "/"
    std::string name = base;
    for (int n = 2; !used.insert(name).second; n++) name = base + " (" + std::to_string(n) + ")";
    return name + "/";
}

static bool addDir(ZipWriter& z, const std::string& dir, const std::string& prefix) {
    DIR* d = opendir(dir.c_str());
    if (!d) return false;
    bool ok = true;
    while (dirent* de = readdir(d)) {
        std::string name = de->d_name;
        if (name == "." || name == "..") continue;
        ok = (de->d_type == DT_DIR ? addDir(z, dir + name + "/", prefix + name + "/")
                                   : z.addFile(prefix + name, dir + name)) && ok;
    }
    closedir(d);
    return ok;
}

static bool addSave(ZipWriter& z, const SaveEntry& e, const std::string& folder) {
    Result rc = fsdevMountSaveDataReadOnly("sv", e.appId, e.uid);
    if (R_FAILED(rc)) {
        printf("[error] mount %016lX: 0x%X\n", e.appId, rc);
        return false;
    }
    bool ok = addDir(z, "sv:/", folder);
    printf("[%s] %s\n", ok ? "ok" : "error", e.name.c_str());
    fsdevUnmountDevice("sv");
    return ok;
}

static std::string zipError(bool cancel, bool tooBig, bool closed, bool allFailed) {
    if (cancel) return "Send cancelled";
    if (tooBig) return TOO_BIG;
    if (!closed) return "Could not write ZIP to SD card";
    return allFailed ? "Could not copy any save" : "";
}

// Writes the ZIP. One save: files at the ZIP root, as in a JKSV ZIP backup.
// More saves: one folder for each save. A save that fails goes to failed; the other saves are still added.
static std::string zipSaves(const std::vector<const SaveEntry*>& items, Progress& p,
                            std::vector<const SaveEntry*>& failed) {
    ZipWriter z;
    if (!z.open(TMP_ZIP)) return "Could not create ZIP on SD card";
    z.keepGoing = [&] { return !p.cancel && z.size() <= TG_LIMIT; };
    std::set<std::string> used;
    for (size_t i = 0; i < items.size() && z.keepGoing(); i++) {
        p.setText("Compressing " + items[i]->name + " (" + std::to_string(i + 1) + "/" +
                  std::to_string(items.size()) + ")");
        p.frac = float(i) / items.size();
        std::string folder = items.size() == 1 ? "" : folderName(*items[i], used);
        if (!addSave(z, *items[i], folder)) failed.push_back(items[i]);
    }
    bool tooBig = z.size() > TG_LIMIT;
    return zipError(p.cancel, tooBig, z.close(), failed.size() == items.size());
}

static std::string checkSize() {
    struct stat st;
    if (stat(TMP_ZIP, &st) != 0) return "ZIP not found";
    return st.st_size <= TG_LIMIT ? "" : TOO_BIG;
}

static std::string caption(const std::vector<const SaveEntry*>& items, const std::vector<const SaveEntry*>& failed) {
    std::string c = "SaveGram - " + stamp("%d/%m/%Y %H:%M");
    for (const SaveEntry* e : items) {
        bool bad = std::find(failed.begin(), failed.end(), e) != failed.end();
        std::string line = "\n- " + e->name + " (" + e->user + ")" + (bad ? " - ERROR: not copied or incomplete" : "");
        if (c.size() + line.size() > 1000) return c + "\n...";  // caption limit is 1024 characters
        c += line;
    }
    return c;
}

static std::string resultText(size_t sent, size_t failed) {
    std::string s = "Backup sent: " + std::to_string(sent) + " save(s)";
    return failed ? s + ", " + std::to_string(failed) + " with error" : s;
}

std::string copySaveToZip(const SaveEntry& e, const std::string& path, Progress& p) {
    ZipWriter z;
    if (!z.open(path)) return "cannot create " + path;
    z.keepGoing = [&p] { return !p.cancel; };
    bool copied = addSave(z, e, "");
    bool closed = z.close();
    std::string err = p.cancel ? "cancelled" : !copied ? "cannot read every file of the save" : !closed ? "cannot write the ZIP file" : "";
    if (!err.empty()) remove(path.c_str());
    return err;
}

void sendBackup(const Config& cfg, const std::vector<const SaveEntry*>& items, Progress& p) {
    mkdir(APP_DIR, 0777);
    std::vector<const SaveEntry*> failed;
    std::string err = zipSaves(items, p, failed);
    if (err.empty()) err = checkSize();
    if (err.empty()) {
        p.setText("Sending to Telegram...");
        p.frac = 0;
        std::string name = (items.size() == 1 ? safeName(items[0]->name) : "SaveGram") + stamp("_%Y%m%d_%H%M.zip");
        err = tgSendDocument(cfg, TMP_ZIP, name, caption(items, failed), [&p](double f) {
            p.frac = f;
            return !p.cancel;
        });
    }
    remove(TMP_ZIP);
    p.ok = err.empty();
    p.partial = !failed.empty();
    p.setText(err.empty() ? resultText(items.size() - failed.size(), failed.size()) : err);
}
