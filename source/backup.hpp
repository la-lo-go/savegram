#pragma once
#include <atomic>
#include <mutex>
#include <string>
#include <vector>

#include "config.hpp"
#include "saves.hpp"

// State of one send job. The worker thread writes it; the UI thread reads it.
// text holds the current stage while running and the result when done.
struct Progress {
    std::atomic<float> frac{0};
    std::atomic<bool> cancel{false}, done{false}, ok{false};
    std::atomic<bool> partial{false};  // sent, but some saves failed
    std::atomic<bool> noCancel{false};  // the job is at a point where a cancel is not safe: the UI hides Cancel

    // The UI asks for a cancel. Returns false when the job already set noCancel: the press is refused.
    bool tryCancel() { std::lock_guard<std::mutex> l(gate); return !noCancel && (cancel = true); }
    // The job sets noCancel. Returns false when a cancel came first: the job must stop. Check and set are one step.
    bool tryLock() { std::lock_guard<std::mutex> l(gate); return !cancel && (noCancel = true); }

    void setText(const std::string& s) { std::lock_guard<std::mutex> l(m); text = s; }
    std::string getText() { std::lock_guard<std::mutex> l(m); return text; }

private:
    std::mutex m, gate;  // gate: the choice between cancel and noCancel
    std::string text;
};

// Puts the saves of items in one ZIP file and sends it to the Telegram chat.
void sendBackup(const Config& cfg, const std::vector<const SaveEntry*>& items, Progress& p);

// Writes the files of one save at the root of a ZIP file (the JKSV layout). Returns "" or an error text.
// On error it removes the ZIP file. A cancel gives the error "cancelled".
std::string copySaveToZip(const SaveEntry& e, const std::string& path, Progress& p);

// The current local time in strftime format.
std::string stamp(const char* fmt);
