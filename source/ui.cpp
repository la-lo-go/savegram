#include "ui.hpp"

#include <SDL2/SDL_image.h>

#include <cmath>

bool Ui::init() {
    if (SDL_Init(SDL_INIT_VIDEO) < 0 || TTF_Init() < 0) return false;
    IMG_Init(IMG_INIT_JPG | IMG_INIT_PNG);
    win = SDL_CreateWindow("SaveGram", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, 1280, 720, 0);
    if (!win) return false;
    r = SDL_CreateRenderer(win, -1, SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC);
    if (!r) return false;
    SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_BLEND);
    logo = IMG_LoadTexture(r, "romfs:/icon.png");
    return R_SUCCEEDED(plGetSharedFontByType(&shared, PlSharedFontType_Standard));
}

void Ui::quit() {
    for (auto& [k, t] : cache) SDL_DestroyTexture(t);
    if (logo) SDL_DestroyTexture(logo);
    for (auto& [k, f] : fonts) TTF_CloseFont(f);
    if (r) SDL_DestroyRenderer(r);
    if (win) SDL_DestroyWindow(win);
    IMG_Quit();
    TTF_Quit();
    SDL_Quit();
}

TTF_Font* Ui::font(int size) {
    TTF_Font*& f = fonts[size];
    if (!f) f = TTF_OpenFontRW(SDL_RWFromConstMem(shared.address, shared.size), 1, size);
    return f;
}

void Ui::rect(int x, int y, int w, int h, SDL_Color c, int radius) {
    fill(c);
    SDL_Rect mid{x, y + radius, w, h - 2 * radius};
    SDL_RenderFillRect(r, &mid);
    for (int i = 0; i < radius; i++) {  // one scanline per row of the rounded corners
        float dy = radius - i - 0.5f;
        int dx = radius - int(sqrtf(radius * radius - dy * dy));
        SDL_Rect top{x + dx, y + i, w - 2 * dx, 1}, bottom{x + dx, y + h - 1 - i, w - 2 * dx, 1};
        SDL_RenderFillRect(r, &top);
        SDL_RenderFillRect(r, &bottom);
    }
}

// Cuts s at a UTF-8 character boundary and adds "..." until it fits in maxW pixels.
std::string Ui::fit(std::string s, int size, int maxW) {
    int w = 0;
    TTF_SizeUTF8(font(size), s.c_str(), &w, nullptr);
    while (maxW > 0 && w > maxW && !s.empty()) {
        while (!s.empty() && (s.back() & 0xC0) == 0x80) s.pop_back();
        if (!s.empty()) s.pop_back();
        TTF_SizeUTF8(font(size), (s + "...").c_str(), &w, nullptr);
        if (w <= maxW) return s + "...";
    }
    return s;
}

int Ui::width(const std::string& s, int size) {
    int w = 0;
    if (font(size)) TTF_SizeUTF8(font(size), s.c_str(), &w, nullptr);
    return w;
}

int Ui::ascent(int size) { return font(size) ? TTF_FontAscent(font(size)) : size; }

int Ui::text(const std::string& s0, int x, int y, int size, SDL_Color c, int maxW, Align a) {
    if (s0.empty() || !font(size)) return 0;
    std::string s = fit(s0, size, maxW);
    char key[32];
    snprintf(key, sizeof key, "%d|%02x%02x%02x%02x|", size, c.r, c.g, c.b, c.a);
    SDL_Texture*& t = cache[key + s];
    if (!t) {
        SDL_Surface* surf = TTF_RenderUTF8_Blended(font(size), s.c_str(), c);
        if (!surf) return 0;
        t = SDL_CreateTextureFromSurface(r, surf);
        SDL_FreeSurface(surf);
    }
    int w = 0, h = 0;
    SDL_QueryTexture(t, nullptr, nullptr, &w, &h);
    SDL_Rect dst{x - (a == Align::Center ? w / 2 : a == Align::Right ? w : 0), y, w, h};
    SDL_RenderCopy(r, t, nullptr, &dst);
    return w;
}

int Ui::hint(int x, const char* button, const std::string& label, u64 key, int y) {
    rect(x, y, 30, 30, color::TEXT, 15);
    text(button, x + 15, y + 3, 20, color::BG, 0, Align::Center);
    int end = x + 40 + text(label, x + 40, y + 2, 21, color::SUB);
    hit({x - 10, y - 14, end - x + 20, 58}, key);  // a finger needs a bigger area than the drawing
    return end + 30;
}

const Ui::Hit* Ui::find(int x, int y) const {
    SDL_Point p{x, y};
    for (auto it = hits.rbegin(); it != hits.rend(); ++it)  // the last drawn area is on top
        if (SDL_PointInRect(&p, &it->r)) return &*it;
    return nullptr;
}

u64 Ui::tap(int x, int y, const Hit& pressed) {
    const Hit* h = find(x, y);
    if (!h || !(*h == pressed)) return 0;  // the screen changed under the finger (a job ended, a new screen)
    if (h->cursor) *h->cursor = h->index;
    return h->key;
}

SDL_Texture* Ui::image(const std::vector<u8>& jpeg) {
    if (jpeg.empty()) return nullptr;
    return IMG_LoadTexture_RW(r, SDL_RWFromConstMem(jpeg.data(), jpeg.size()), 1);
}
