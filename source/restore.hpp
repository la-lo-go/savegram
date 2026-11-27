#pragma once
#include <cstdint>
#include <string>
#include <vector>

#include "backup.hpp"
#include "saves.hpp"
#include "updates.hpp"

// Restore of one save from a ZIP file that was sent to the bot.
// Folders on the SD card. The screen deletes the temporary ZIP. The safety copies stay.
extern const char* const RESTORE_ZIP;         // the downloaded ZIP
extern const char* const RESTORE_BACKUP_DIR;  // the copies of the saves, without a final "/"
const long long RESTORE_MAX_DOWNLOAD = 20LL * 1024 * 1024;  // the Bot API limit for downloads

// What the restore screen shows. The UI thread owns it.
struct RestoreState {
    enum Step { Files, Folders, Confirm, Result } step = Files;
    SaveEntry target;                  // the save that the restore replaces
    std::vector<TgDocument> docs;      // the ZIP files of the chat
    std::vector<std::string> folders;  // the saves in a multi-save ZIP, each with its "/"
    std::string zipName, folder;       // the chosen ZIP, and the chosen folder ("" for the ZIP root)
    std::string result;                // the text of the Result step
    bool resultOk = false;
    size_t fileCount = 0;
    uint64_t bytes = 0;
    int cursor = 0, scroll = 0;
};

// Deletes the temporary files of a restore that the app did not finish. Call it at the start.
void restoreCleanup();

// Both functions run on the job thread.
// Downloads the document to RESTORE_ZIP.
void restoreDownload(const std::string& token, const TgDocument& doc, Progress& p);
// Replaces the save of target with the files of folder in RESTORE_ZIP ("" is the ZIP root).
// Order: check the ZIP, copy the current save to RESTORE_BACKUP_DIR, then write. The save is not touched
// before the copy exists and can be read back. If the write fails, the copy goes back into the save.
// Before the save changes, the job calls p.tryLock(): after that, a cancel is refused (a cancel is only safe before).
// The result is in p (ok and text). The copy file stays.
void restoreSave(const SaveEntry& target, const std::string& folder, Progress& p);
