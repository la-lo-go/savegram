#include "saves.hpp"

#include <algorithm>
#include <cstdio>
#include <map>
#include <memory>

std::string SaveEntry::key() const {
    char b[64];
    snprintf(b, sizeof b, "%016lX-%016lX%016lX", appId, uid.uid[0], uid.uid[1]);
    return b;
}

static std::string nickname(AccountUid uid) {
    AccountProfile p;
    AccountProfileBase base{};
    Result rc = accountGetProfile(&p, uid);
    if (R_FAILED(rc)) {
        printf("[error] account profile: 0x%X\n", rc);
        return "Unknown user";
    }
    accountProfileGet(&p, nullptr, &base);
    accountProfileClose(&p);
    return base.nickname;
}

// Fills the game name and icon. Uses the title ID as name when the game is not installed.
static void loadControl(SaveEntry& e) {
    char hex[17];
    snprintf(hex, sizeof hex, "%016lX", e.appId);
    e.name = hex;
    auto data = std::make_unique<NsApplicationControlData>();
    u64 size = 0;
    if (R_FAILED(nsGetApplicationControlData(NsApplicationControlSource_Storage, e.appId, data.get(),
                                             sizeof(*data), &size)))
        return;
    NacpLanguageEntry* lang = nullptr;
    if (R_SUCCEEDED(nacpGetLanguageEntry(&data->nacp, &lang)) && lang && lang->name[0]) e.name = lang->name;
    if (size > sizeof(data->nacp)) e.icon.assign(data->icon, data->icon + (size - sizeof(data->nacp)));
}

time_t readSaveTime(u64 saveId) {
    FsSaveDataExtraData extra{};
    if (R_FAILED(fsReadSaveDataFileSystemExtraDataBySaveDataSpaceId(&extra, sizeof extra, FsSaveDataSpaceId_User, saveId)))
        return 0;
    return extra.timestamp;
}

std::vector<SaveEntry> scanSaves() {
    std::vector<SaveEntry> out;
    FsSaveDataInfoReader reader;
    if (R_FAILED(fsOpenSaveDataInfoReader(&reader, FsSaveDataSpaceId_User))) return out;
    std::map<u64, SaveEntry> games;  // control data cache, one entry per game
    FsSaveDataInfo info;
    s64 count = 0;
    while (R_SUCCEEDED(fsSaveDataInfoReaderRead(&reader, &info, 1, &count)) && count > 0) {
        if (info.save_data_type != FsSaveDataType_Account) continue;
        auto [it, isNew] = games.try_emplace(info.application_id, SaveEntry{info.application_id, {}});
        if (isNew) loadControl(it->second);
        SaveEntry e = it->second;
        e.uid = info.uid;
        e.user = nickname(info.uid);
        e.saveId = info.save_data_id;
        e.saved = readSaveTime(info.save_data_id);
        out.push_back(std::move(e));
    }
    fsSaveDataInfoReaderClose(&reader);
    std::sort(out.begin(), out.end(), [](const SaveEntry& a, const SaveEntry& b) {
        return a.name != b.name ? a.name < b.name : a.user < b.user;
    });
    return out;
}
