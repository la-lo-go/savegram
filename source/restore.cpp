#include "restore.hpp"

#include <dirent.h>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <cstdio>

#include "restoreplan.hpp"
#include "telegram.hpp"
#include "unzip.hpp"

const char* const RESTORE_ZIP = "sdmc:/switch/SaveGram/restore.zip";
const char* const RESTORE_BACKUP_DIR = "sdmc:/switch/SaveGram/restore-backup";

static const char* const RESTORE_TMP = "sdmc:/switch/SaveGram/restore-file.tmp";  // one file of a ZIP, before it goes to the save
static const char* const MOUNT = "sv";
static const std::string ROOT = "sv:/";
static const size_t BLOCK = 64 * 1024;

void restoreCleanup() {
    remove(RESTORE_ZIP);
    remove(RESTORE_TMP);
}

static void finish(Progress& p, bool ok, const std::string& text) {
    p.ok = ok;
    p.setText(text);
}

// A stop before the save changed. A cancel is not an error.
static void stopEarly(Progress& p, const std::string& err) {
    finish(p, false, p.cancel ? "Restore cancelled" : "Nothing was changed: " + err);
}

static std::string hex(Result rc) {
    char b[16];
    snprintf(b, sizeof b, "0x%X", (unsigned)rc);
    return b;
}

// ---------------------------------------------------------------- download

void restoreDownload(const std::string& token, const TgDocument& doc, Progress& p) {
    mkdir(APP_DIR, 0777);
    p.setText("Downloading " + doc.fileName);
    std::string err = tgDownload(token, doc.fileId, RESTORE_ZIP, RESTORE_MAX_DOWNLOAD, [&p](double f) {
        p.frac = f;
        return !p.cancel;
    });
    finish(p, err.empty(), err.empty() ? "ZIP downloaded" : err);
}

// ---------------------------------------------------------------- the writable save

// The save of one game and user, mounted for writing as "sv:". The destructor unmounts it on every path.
struct SaveMount {
    Result rc;
    explicit SaveMount(const SaveEntry& e) : rc(fsdevMountSaveData(MOUNT, e.appId, e.uid)) {}
    ~SaveMount() {
        if (R_SUCCEEDED(rc)) fsdevUnmountDevice(MOUNT);
    }
    SaveMount(const SaveMount&) = delete;
    SaveMount& operator=(const SaveMount&) = delete;
};

// Stops the Home button while the save changes. It works only when SaveGram runs as an application: the result is not checked.
struct HomeBlock {
    HomeBlock() { appletBeginBlockingHomeButton(0); }
    ~HomeBlock() { appletEndBlockingHomeButton(); }
    HomeBlock(const HomeBlock&) = delete;
    HomeBlock& operator=(const HomeBlock&) = delete;
};

// The journal of the save limits how much one commit can hold. Returns the bytes to write before each commit.
static uint64_t journalLimit(const SaveEntry& t) {
    FsSaveDataExtraData extra{};
    Result rc = fsReadSaveDataFileSystemExtraDataBySaveDataSpaceId(&extra, sizeof extra, FsSaveDataSpaceId_User, t.saveId);
    return commitLimit(R_SUCCEEDED(rc) ? extra.journal_size : 0);  // when unknown, the smallest limit is safe
}

// Writes the changes to the save.
static std::string commit() {
    Result rc = fsdevCommitDevice(MOUNT);
    return R_SUCCEEDED(rc) ? "" : "cannot commit the save (" + hex(rc) + ")";
}

// A file in the save. The destructor closes it.
struct SaveFile {
    FILE* f;
    std::string path;
    ~SaveFile() { close(); }
    bool close() {
        bool ok = !f || fclose(f) == 0;
        f = nullptr;
        return ok;
    }
};

// Closes the file, commits, and opens it again to add more data.
static std::string flush(SaveFile& s) {
    if (!s.close()) return "cannot write " + s.path;
    std::string r = commit();
    if (!r.empty()) return r;
    s.f = fopen(s.path.c_str(), "ab");
    return s.f ? "" : "cannot open " + s.path + " again";
}

static std::string pump(FILE* in, SaveFile& s, uint64_t limit) {
    std::vector<uint8_t> buf(BLOCK);
    for (uint64_t since = 0;;) {
        size_t n = fread(buf.data(), 1, size_t(std::min<uint64_t>(BLOCK, limit - since)), in);
        if (n == 0) return ferror(in) ? "cannot read the temporary file" : "";
        if (fwrite(buf.data(), 1, n, s.f) != n) return "cannot write " + s.path;
        since += n;
        if (since < limit) continue;
        std::string r = flush(s);  // a full journal would fail the file and the rollback
        if (!r.empty()) return r;
        since = 0;
    }
}

// Copies a file of the SD card into the save. It commits after each limit bytes, and at the end.
static std::string copyToSave(const std::string& src, const std::string& dst, uint64_t limit) {
    FILE* in = fopen(src.c_str(), "rb");
    if (!in) return "cannot read the temporary file";
    SaveFile s{fopen(dst.c_str(), "wb"), dst};
    std::string r = s.f ? pump(in, s, limit) : "cannot create " + dst;
    fclose(in);
    if (!s.close() && r.empty()) r = "cannot write " + dst;
    return r.empty() ? commit() : r;
}

// The names inside dir, and which of them are folders. The caller deletes after it read all of them.
static std::string listDir(const std::string& dir, std::vector<std::pair<std::string, bool>>& out) {
    DIR* d = opendir(dir.c_str());
    if (!d) return "cannot read the folder " + dir;
    errno = 0;
    while (dirent* de = readdir(d)) {
        std::string name = de->d_name;
        if (name != "." && name != "..") out.push_back({name, de->d_type == DT_DIR});
    }
    bool failed = errno != 0;  // readdir returns null at the end and on an error
    closedir(d);
    return failed ? "cannot read the folder " + dir : "";
}

// Deletes one file or folder and commits. A commit for each item keeps the journal of a big save from filling.
static std::string removeOne(const std::string& path, bool dir) {
    if ((dir ? rmdir(path.c_str()) : unlink(path.c_str())) != 0) return "cannot delete " + path;
    return commit();
}

// Deletes everything inside dir (it ends with "/").
static std::string removeAll(const std::string& dir) {
    std::vector<std::pair<std::string, bool>> kids;
    std::string r = listDir(dir, kids);
    for (size_t i = 0; i < kids.size() && r.empty(); i++) {
        std::string path = dir + kids[i].first;
        if (kids[i].second) r = removeAll(path + "/");
        if (r.empty()) r = removeOne(path, kids[i].second);
    }
    return r;
}

static std::string makeDir(const std::string& dir) {
    if (mkdir((ROOT + dir).c_str(), 0777) != 0) return "cannot create the folder " + dir;
    return commit();
}

// Makes the folders and writes the files of the plan. Each file goes through the SD card: the ZIP reader
// writes it there (this checks the CRC before the save is touched), then copyToSave copies it in parts.
// The extract has no cancel: the job ignores a cancel after the save changed.
static std::string fillSave(ZipReader& z, const RestorePlan& plan, Progress& p, const std::string& what, uint64_t limit) {
    std::string r;
    for (size_t i = 0; i < plan.dirs.size() && r.empty(); i++) r = makeDir(plan.dirs[i]);
    for (size_t i = 0; i < plan.files.size() && r.empty(); i++) {
        p.frac = float(i) / plan.files.size();
        p.setText(what + " " + std::to_string(i + 1) + "/" + std::to_string(plan.files.size()));
        r = z.extract(*plan.files[i].entry, RESTORE_TMP, nullptr);
        if (r.empty()) r = copyToSave(RESTORE_TMP, ROOT + plan.files[i].path, limit);
        remove(RESTORE_TMP);
        if (!r.empty()) r = plan.files[i].path + ": " + r;
    }
    return r;
}

static std::string replaceSave(ZipReader& z, const RestorePlan& plan, Progress& p, const std::string& what, uint64_t limit) {
    std::string r = removeAll(ROOT);
    return r.empty() ? fillSave(z, plan, p, what, limit) : r;
}

// ---------------------------------------------------------------- checks and the safety copy

// Opens a ZIP and plans its root. Returns "" or an error text.
static std::string openRoot(ZipReader& z, RestorePlan& plan, const std::string& path, const std::string& folder) {
    if (!z.open(path)) return z.error();
    return buildPlan(z.entries(), folder, plan);
}

// Unpacks each file of the plan to the temporary file and deletes it. The ZIP reader checks the CRC.
// A cancel stops it. This finds a damaged ZIP before the save is touched.
static std::string verifyEntries(ZipReader& z, const RestorePlan& plan, Progress& p, const std::string& what) {
    std::string r;
    for (size_t i = 0; i < plan.files.size() && r.empty(); i++) {
        p.frac = float(i) / plan.files.size();
        p.setText(what + " " + std::to_string(i + 1) + "/" + std::to_string(plan.files.size()));
        r = z.extract(*plan.files[i].entry, RESTORE_TMP, [&p] { return !p.cancel; });
    }
    remove(RESTORE_TMP);
    return r;
}

// The copy must be readable, its data must be sound and its names must map to the save again: it is the only way back.
static std::string checkCopy(const std::string& path, Progress& p) {
    ZipReader z;
    RestorePlan plan;
    std::string r = openRoot(z, plan, path, "");
    if (r.empty()) r = verifyEntries(z, plan, p, "Checking the copy");
    return r.empty() ? "" : "the copy of the current save is not usable (" + r + ")";
}

static std::string makeCopy(const SaveEntry& t, const std::string& path, Progress& p) {
    mkdir(RESTORE_BACKUP_DIR, 0777);
    std::string r = copySaveToZip(t, path, p);
    if (!r.empty()) return "cannot copy the current save: " + r;
    r = checkCopy(path, p);
    if (!r.empty()) remove(path.c_str());
    return r;
}

static std::string rollback(const std::string& backup, Progress& p, uint64_t limit) {
    ZipReader z;
    RestorePlan plan;
    std::string r = openRoot(z, plan, backup, "");
    return r.empty() ? replaceSave(z, plan, p, "Putting the old save back", limit) : r;
}

// ---------------------------------------------------------------- restore

// The save is mounted. Writes the new files. On an error, puts the copy back.
static void swapSave(ZipReader& z, const RestorePlan& plan, const std::string& backup, Progress& p, uint64_t limit) {
    std::string err = replaceSave(z, plan, p, "Restoring", limit);
    if (err.empty()) return finish(p, true, "Save restored: " + std::to_string(plan.files.size()) + " files");
    std::string back = rollback(backup, p, limit);
    if (back.empty()) return finish(p, false, "Restore failed: " + err + ". The old save is back.");
    finish(p, false, "Restore failed: " + err + ". The old save could not be put back (" + back +
                         "). Your copy of the old save is " + backup);
}

static std::string copyName(const SaveEntry& t) {
    std::string name = saveFolderName(t.name, t.user);
    name.pop_back();  // the "/"
    return std::string(RESTORE_BACKUP_DIR) + "/" + name + stamp(" %Y%m%d_%H%M%S") + ".zip";
}

// Checks the new ZIP and copies the old save. Returns "" when the save may change now.
static std::string prepare(const SaveEntry& t, const std::string& folder, const std::string& backup, ZipReader& z,
                           RestorePlan& plan, Progress& p) {
    std::string err = openRoot(z, plan, RESTORE_ZIP, folder);
    if (err.empty() && plan.files.empty()) err = "the ZIP has no files for this save";
    if (err.empty()) err = verifyEntries(z, plan, p, "Checking the ZIP");
    if (!err.empty()) return err;
    mkdir(APP_DIR, 0777);
    p.setText("Saving a copy of the current save...");
    return makeCopy(t, backup, p);
}

void restoreSave(const SaveEntry& t, const std::string& folder, Progress& p) {
    ZipReader z;
    RestorePlan plan;
    std::string backup = copyName(t);
    std::string err = prepare(t, folder, backup, z, plan, p);
    if (!err.empty()) return stopEarly(p, err);
    SaveMount mount(t);
    if (R_FAILED(mount.rc)) return stopEarly(p, "cannot open the save (" + hex(mount.rc) + ")");
    // From here on, the save changes: a stop would leave it half written. A cancel that came first wins.
    if (!p.tryLock()) return stopEarly(p, "");
    HomeBlock home;
    swapSave(z, plan, backup, p, journalLimit(t));
}
