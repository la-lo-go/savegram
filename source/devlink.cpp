#include "devlink.hpp"

#include <poll.h>
#include <sys/socket.h>
#include <zlib.h>

#include <cstdio>
#include <map>
#include <sstream>
#include <vector>

static const std::map<std::string, u64> BUTTONS = {
    {"A", HidNpadButton_A},       {"B", HidNpadButton_B},       {"X", HidNpadButton_X},
    {"Y", HidNpadButton_Y},       {"L", HidNpadButton_L},       {"R", HidNpadButton_R},
    {"ZL", HidNpadButton_ZL},     {"ZR", HidNpadButton_ZR},     {"PLUS", HidNpadButton_Plus},
    {"MINUS", HidNpadButton_Minus}, {"UP", HidNpadButton_Up},   {"DOWN", HidNpadButton_Down},
    {"LEFT", HidNpadButton_Left}, {"RIGHT", HidNpadButton_Right},
};

u64 DevLink::poll(Ui& ui) {
    if (sock < 0) return 0;
    pollfd p{sock, POLLIN, 0};
    char b[256];
    // poll() with no wait: the socket is also stdout, so it must stay blocking for the log
    while (::poll(&p, 1, 0) > 0 && (p.revents & POLLIN)) {
        ssize_t n = recv(sock, b, sizeof b, 0);
        if (n <= 0) return sock = -1, 0;  // the PC closed the link
        pending.append(b, n);
    }
    u64 keys = 0;
    for (size_t nl; (nl = pending.find('\n')) != std::string::npos; pending.erase(0, nl + 1))
        keys |= run(ui, pending.substr(0, nl));
    return keys;
}

u64 DevLink::run(Ui& ui, const std::string& line) {
    std::istringstream in(line);
    std::string cmd;
    int x = 0, y = 0;
    in >> cmd >> x >> y;
    if (cmd == "shot") return shot = true, 0;
    if (cmd == "tap") {
        const Ui::Hit* h = ui.find(x, y);  // the areas of the last drawn frame
        return h ? ui.tap(x, y, *h) : 0;
    }
    auto it = BUTTONS.find(cmd);
    if (it != BUTTONS.end()) return it->second;
    printf("[devlink] unknown command: %s\n", line.c_str());
    return 0;
}

void DevLink::sendShot(SDL_Renderer* r) {
    if (!shot) return;
    shot = false;
    const int w = 1280, h = 720;
    std::vector<u8> px(w * h * 4);  // ABGR8888 is R, G, B, A in memory on this CPU
    if (SDL_RenderReadPixels(r, nullptr, SDL_PIXELFORMAT_ABGR8888, px.data(), w * 4) != 0)
        return (void)printf("[devlink] shot failed: %s\n", SDL_GetError());
    uLongf size = compressBound(px.size());
    std::vector<u8> z(size);
    if (compress2(z.data(), &size, px.data(), px.size(), 1) != Z_OK) return (void)printf("[devlink] shot failed\n");
    flockfile(stdout);  // a worker thread must not print in the middle of the image
    printf("#SHOT %d %d %lu\n", w, h, (unsigned long)size);
    fwrite(z.data(), 1, size, stdout);
    fflush(stdout);
    funlockfile(stdout);
}
