#pragma once
#include <switch.h>
#include <ctime>

#include <string>
#include <vector>

struct SaveEntry {
    u64 appId;
    AccountUid uid;
    std::string name, user;
    time_t saved = 0;      // the last time the game wrote this save; 0 when unknown
    u64 saveId = 0;        // the ID of the save data, to read its extra data (journal size)
    std::vector<u8> icon;  // JPEG from the control data; empty when the game is not installed

    std::string key() const;
};

// Reads the time of the last write of a save again. Returns 0 when it is unknown.
time_t readSaveTime(u64 saveId);

// Lists the account save data of all users, sorted by game name.
std::vector<SaveEntry> scanSaves();
