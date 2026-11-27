#pragma once
#include <ctime>
#include <set>
#include <string>

// The app folder on the SD card. It holds the .nro, the config file and the temporary ZIP.
extern const char* APP_DIR;
// The INI file. The user can edit the Telegram keys on a PC or in the app; the app writes the rest.
extern const char* CONFIG_PATH;

struct Config {
    std::string token, chatId;
    int intervalHours = -1;          // -1 = manual only, 0 = each time the app opens
    time_t lastSent = 0;
    std::set<std::string> selected;  // SaveEntry::key() values

    bool load();  // true on the first start: there was no file, so it wrote a template
    bool save() const;  // false when the SD card write fails
    bool ready() const { return !token.empty() && !chatId.empty(); }
};
