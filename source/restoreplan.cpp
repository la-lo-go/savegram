#include "restoreplan.hpp"

#include <algorithm>
#include <cctype>
#include <cstring>
#include <map>

static const size_t MAX_PATH_LEN = 500;  // the save file system stops at 0x300 bytes, with the "sv:/" prefix

std::string safeName(std::string s) {
    for (char& c : s)
        if (strchr("\\/:*?\"<>|", c)) c = '_';
    return s;
}

std::string saveFolderName(const std::string& game, const std::string& user) {
    return safeName(game + " [" + user + "]") + "/";
}

static std::string lower(std::string s) {
    for (char& c : s) c = char(tolower((unsigned char)c));
    return s;
}

bool hasZipExtension(const std::string& name) {
    return name.size() > 4 && lower(name.substr(name.size() - 4)) == ".zip";
}

// Removes a trailing " (2)", " (3)"... that a multi-save ZIP adds when two saves have the same name.
static std::string withoutCounter(const std::string& s) {
    size_t open = s.rfind(" (");
    if (open == std::string::npos || s.back() != ')' || s.size() < open + 4) return s;
    std::string digits = s.substr(open + 2, s.size() - open - 3);
    return digits.find_first_not_of("0123456789") == std::string::npos ? s.substr(0, open) : s;
}

// "Game [User]" without its "/": the game part and the user part are not empty, and the name ends with "]".
static bool isSaveFolder(const std::string& top) {
    std::string t = withoutCounter(top);
    size_t open = t.find(" [");
    return open != std::string::npos && open > 0 && t.size() > open + 3 && t.back() == ']';
}

std::vector<std::string> multiFolders(const std::vector<ZipEntry>& entries) {
    std::vector<std::string> out;
    for (const ZipEntry& e : entries) {
        size_t slash = e.name.find('/');
        if (slash == std::string::npos || !isSaveFolder(e.name.substr(0, slash))) return {};
        std::string top = e.name.substr(0, slash + 1);
        if (std::find(out.begin(), out.end(), top) == out.end()) out.push_back(top);
    }
    return out;
}

size_t pickFolder(const std::vector<std::string>& folders, const std::string& target) {
    auto it = std::find(folders.begin(), folders.end(), target);
    return it == folders.end() ? 0 : size_t(it - folders.begin());
}

// Tracks what each path is. Folders and files must not share a name. The save file system compares names byte for byte,
// so two names that differ only in letter case would make two entries, and a program can confuse them. They are refused.
struct Names {
    struct Kind {
        std::string path;  // the name as the ZIP writes it
        bool dir;
    };
    std::map<std::string, Kind> seen;  // by lower case path

    // Returns false on a conflict. A repeated folder with the same letters is fine; a repeated file is not.
    bool add(const std::string& path, bool dir) {
        auto r = seen.emplace(lower(path), Kind{path, dir});
        return r.second || (dir && r.first->second.dir && r.first->second.path == path);
    }
    bool has(const std::string& path) const { return seen.count(lower(path)) != 0; }
};

static std::string conflict(const std::string& path) {
    return "the ZIP has two names for " + path.substr(0, 60) + " (a file and a folder, or letters in a different case)";
}

// Adds each parent folder of path to the plan (parents first).
static std::string addParents(const std::string& path, Names& names, RestorePlan& plan) {
    for (size_t slash = path.find('/'); slash != std::string::npos; slash = path.find('/', slash + 1)) {
        std::string dir = path.substr(0, slash);
        bool fresh = !names.has(dir);
        if (!names.add(dir, true)) return conflict(dir);
        if (fresh) plan.dirs.push_back(dir);
    }
    return "";
}

static std::string addEntry(const ZipEntry& e, const std::string& rel, Names& names, RestorePlan& plan) {
    std::string path = e.dir ? rel.substr(0, rel.size() - 1) : rel;
    if (path.size() > MAX_PATH_LEN) return "a path in the ZIP is too long: " + path.substr(0, 60);
    std::string r = addParents(path, names, plan);
    if (!r.empty()) return r;
    bool fresh = !names.has(path);
    if (!names.add(path, e.dir)) return conflict(path);
    if (e.dir && fresh) plan.dirs.push_back(path);
    if (!e.dir) plan.files.push_back({&e, path}), plan.bytes += e.size;
    return "";
}

std::string buildPlan(const std::vector<ZipEntry>& entries, const std::string& folder, RestorePlan& plan) {
    Names names;
    plan = RestorePlan{};
    for (const ZipEntry& e : entries) {
        if (e.name.compare(0, folder.size(), folder) != 0) continue;  // an entry of another folder
        std::string rel = e.name.substr(folder.size());
        if (rel.empty()) continue;  // the folder entry itself
        std::string r = addEntry(e, rel, names, plan);
        if (!r.empty()) return r;
    }
    return "";
}

uint64_t commitLimit(int64_t journalSize) {
    const uint64_t unknown = 64 * 1024, margin = 64 * 1024;
    if (journalSize <= 0) return unknown;
    uint64_t journal = uint64_t(journalSize);
    return journal - std::min(margin, journal / 2);  // a small journal gives half of it
}
