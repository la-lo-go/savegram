#pragma once
#include <switch.h>

// Internet connection state from the system (nifm service). Needs nifmInitialize().
// It is only shown to the user; it never blocks a send.
struct NetStatus {
    bool available = false;  // nifmInitialize() worked
    bool online = false;
    NifmInternetConnectionType type{};
    u32 wifiBars = 0;  // signal strength 0..3, for Wi-Fi only

    void refresh() {
        if (!available) return;
        NifmInternetConnectionStatus status{};
        online = R_SUCCEEDED(nifmGetInternetConnectionStatus(&type, &wifiBars, &status)) &&
                 status == NifmInternetConnectionStatus_Connected;
    }
};
