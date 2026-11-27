#pragma once
#include <SDL2/SDL.h>
#include <switch.h>

#include <string>

#include "ui.hpp"

// Test link to the PC. It works only when nxlink started the app (scripts/devlink.py is the PC side).
// The PC sends one command per line on the log socket:
//   a button: A B X Y L R ZL ZR PLUS MINUS UP DOWN LEFT RIGHT
//   tap X Y   taps the screen at (X, Y), like a finger
//   shot      sends the next frame: "#SHOT <w> <h> <size>\n", then <size> bytes of zlib-compressed RGBA
struct DevLink {
    int sock = -1;

    u64 poll(Ui& ui);                // reads the new commands; returns the buttons they press
    void sendShot(SDL_Renderer* r);  // call after drawing and before present

private:
    std::string pending;  // a command line that is not complete yet
    bool shot = false;
    u64 run(Ui& ui, const std::string& line);
};
