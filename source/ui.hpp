#pragma once
#include <SDL2/SDL.h>
#include <SDL2/SDL_ttf.h>
#include <switch.h>

#include <map>
#include <string>
#include <unordered_map>
#include <vector>

namespace color {
const SDL_Color BG{15, 17, 23, 255}, CARD{27, 30, 39, 255}, CARD_HI{39, 44, 57, 255}, LINE{60, 66, 82, 255},
    TEXT{236, 239, 245, 255}, SUB{139, 147, 165, 255}, ACCENT{42, 171, 238, 255}, OK{76, 195, 120, 255},
    BAD{235, 87, 87, 255}, SHADE{0, 0, 0, 170};
}

enum class Align { Left, Center, Right };

// Thin drawing layer over SDL2: rounded rectangles, cached text and JPEG images.
class Ui {
public:
    SDL_Renderer* r = nullptr;
    SDL_Texture* logo = nullptr;  // the app icon (48 x 48) from RomFS, or nullptr when it did not load

    bool init();
    void quit();
    void clear() { hits.clear(), fill(color::BG), SDL_RenderClear(r); }
    void present() { SDL_RenderPresent(r); }
    void rect(int x, int y, int w, int h, SDL_Color c, int radius = 0);
    int text(const std::string& s, int x, int y, int size, SDL_Color c, int maxW = 0, Align a = Align::Left);
    SDL_Texture* image(const std::vector<u8>& jpeg);
    int width(const std::string& s, int size);  // pixel width of s, without drawing it
    int ascent(int size);  // pixels from the top of a text to its baseline
    // Draws a round button glyph and its label, and makes it touchable as key. y is the top of the glyph;
    // the default is the footer. Returns the x for the next hint.
    int hint(int x, const char* button, const std::string& label, u64 key, int y = 676);

    // Touch: each frame registers the areas it draws. A tap on an area acts as a press of its key,
    // after it sets *cursor = index (to select a row first).
    struct Hit {
        SDL_Rect r;
        u64 key;
        int* cursor;
        int index;
        bool operator==(const Hit& o) const {
            return key == o.key && cursor == o.cursor && index == o.index && SDL_RectEquals(&r, &o.r);
        }
    };
    void hit(const SDL_Rect& r, u64 key, int* cursor = nullptr, int index = 0) { hits.push_back({r, key, cursor, index}); }
    const Hit* find(int x, int y) const;  // the top area at (x, y) in the last drawn frame, or nullptr
    // Presses the area at (x, y) only when it is still the area the finger went down on. Returns its key, or 0.
    u64 tap(int x, int y, const Hit& pressed);

private:
    std::vector<Hit> hits;  // cleared by clear(), in draw order
    SDL_Window* win = nullptr;
    PlFontData shared{};
    std::map<int, TTF_Font*> fonts;
    std::unordered_map<std::string, SDL_Texture*> cache;

    void fill(SDL_Color c) { SDL_SetRenderDrawColor(r, c.r, c.g, c.b, c.a); }
    TTF_Font* font(int size);
    std::string fit(std::string s, int size, int maxW);
};
