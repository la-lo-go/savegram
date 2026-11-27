#include "config.hpp"

#include <sys/stat.h>

#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <sstream>

const char* APP_DIR = "sdmc:/switch/SaveGram";
const char* CONFIG_PATH = "sdmc:/switch/SaveGram/config.ini";

static std::string trim(const std::string& s) {
    size_t a = s.find_first_not_of(" \t\r\n"), b = s.find_last_not_of(" \t\r\n");
    return a == std::string::npos ? "" : s.substr(a, b - a + 1);
}

static void setValue(Config& c, const std::string& k, const std::string& v) {
    if (k == "bot_token") c.token = v;
    else if (k == "chat_id") c.chatId = v;
    else if (k == "interval_hours") c.intervalHours = atoi(v.c_str());
    else if (k == "last_sent") c.lastSent = strtoll(v.c_str(), nullptr, 10);
    else if (k == "selected") {
        std::stringstream ss(v);
        for (std::string id; std::getline(ss, id, ',');)
            if (!(id = trim(id)).empty()) c.selected.insert(id);
    }
}

bool Config::load() {
    std::ifstream f(CONFIG_PATH);
    if (!f) {  // a power cut came between remove and rename in save()
        rename((std::string(CONFIG_PATH) + ".tmp").c_str(), CONFIG_PATH);
        f.open(CONFIG_PATH);
    }
    if (!f) {
        save();  // first start: write the template
        return true;
    }
    for (std::string line; std::getline(f, line);) {
        if (line.rfind("\xEF\xBB\xBF", 0) == 0) line.erase(0, 3);  // UTF-8 BOM from Windows editors
        size_t eq = line.find('=');
        if (eq != std::string::npos && line[0] != ';' && line[0] != '#')
            setValue(*this, trim(line.substr(0, eq)), trim(line.substr(eq + 1)));
    }
    return false;
}

// Writes a temporary file first, so a power cut during the write cannot erase the token.
bool Config::save() const {
    const std::string tmp = std::string(CONFIG_PATH) + ".tmp";
    mkdir(APP_DIR, 0777);
    std::ofstream f(tmp, std::ios::trunc);
    f << "; SaveGram. Change these values here or in the app (- button, Settings).\n"
         "[telegram]\n"
         "; Bot token from @BotFather (example: 123456789:ABCdef...)\n"
         "bot_token=" << token << "\n"
         "; Chat ID. Send /start to your bot: the app finds it by itself. You can also type it here.\n"
         "chat_id=" << chatId << "\n\n"
         "[backup]\n"
         "; -1 = manual only, 0 = every app open, N = every N hours\n"
         "interval_hours=" << intervalHours << "\n"
         "last_sent=" << (long long)lastSent << "\n"
         "; Marked saves (managed by the app)\n"
         "selected=";
    const char* sep = "";
    for (const auto& id : selected) f << sep << id, sep = ",";
    f << "\n";
    f.close();
    if (!f) return remove(tmp.c_str()), false;
    remove(CONFIG_PATH);  // the SD driver does not rename over an existing file
    return rename(tmp.c_str(), CONFIG_PATH) == 0;
}
