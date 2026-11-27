#pragma once
#include <cstdint>
#include <string>
#include <vector>

#include "unzip.hpp"

// Logic of the restore that needs no libnx. It decides what goes into the save. It never touches a file.

// Replaces the characters that a file name cannot hold with "_".
std::string safeName(std::string s);

// The folder name of a save in a multi-save ZIP: "Game [User]/". It has no " (2)" suffix.
std::string saveFolderName(const std::string& game, const std::string& user);

// True when the name ends with ".zip" (any case).
bool hasZipExtension(const std::string& name);

// The top-level folders of a multi-save ZIP, in ZIP order, each with its "/".
// The result is empty when any entry is outside a folder named "* [*]", or when the ZIP has no entries.
std::vector<std::string> multiFolders(const std::vector<ZipEntry>& entries);

// The index of target in folders, or 0 when it is not there.
size_t pickFolder(const std::vector<std::string>& folders, const std::string& target);

struct RestoreFile {
    const ZipEntry* entry;
    std::string path;  // the path in the save, without a leading "/"
};

// What to write into the save. dirs has each folder once, parents first. All names are checked.
struct RestorePlan {
    std::vector<std::string> dirs;
    std::vector<RestoreFile> files;
    uint64_t bytes = 0;
};

// Maps the entries of one save to save paths. folder is the prefix to remove ("Game [User]/"), or "" for the ZIP root.
// With a folder, entries of other folders are skipped.
// Returns an error text when a name would put a file where a folder is (or the reverse), when two names differ only
// in letter case in any part (even two folders: "a/x" and "A/y"), or when a path is too long. Returns "" on success.
// A plan can have no files: the caller decides if that is allowed. The pointers in files stay valid while entries lives.
std::string buildPlan(const std::vector<ZipEntry>& entries, const std::string& folder, RestorePlan& plan);

// The most bytes to write into a save file before a commit. A commit must hold all the changes since the last commit,
// and the journal of the save limits that. The limit is always below the journal size:
// the journal size minus 64 KiB, or half of the journal size when the journal is smaller than 128 KiB.
// Use a journal size of 0 when it is not known: the limit is then 64 KiB.
uint64_t commitLimit(int64_t journalSize);
