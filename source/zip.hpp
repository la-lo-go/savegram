#pragma once
#include <cstdint>
#include <cstdio>
#include <functional>
#include <string>
#include <vector>

// Minimal ZIP writer (deflate, no ZIP64). Telegram limits bot uploads to 50 MB, so 4 GB is never reached.
class ZipWriter {
public:
    std::function<bool()> keepGoing;  // checked for each 64 KiB chunk; false stops addFile

    bool open(const std::string& path);
    long size() const { return f ? ftell(f) : 0; }
    bool addFile(const std::string& name, const std::string& srcPath);
    bool close();  // writes the central directory

private:
    struct Entry {
        std::string name;
        uint32_t crc, csize, usize, offset;
    };
    FILE* f = nullptr;
    uint16_t dosTime = 0, dosDate = 0;
    std::vector<Entry> entries;

    bool deflateFile(FILE* in, Entry& e);
    void header(std::vector<uint8_t>& b, uint32_t sig, const Entry& e, bool central);
};
