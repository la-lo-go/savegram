#pragma once
#include <cstdint>
#include <cstdio>
#include <functional>
#include <string>
#include <vector>

// Safe ZIP reader. It reads the central directory (not the local headers), so data descriptors and extra fields work.
// It refuses ZIP64, encryption, methods other than 0 (stored) and 8 (deflate), multi-disk archives,
// more than 10000 entries, and more than 1 GiB in total.
// There is no ratio limit (deflate of zeros is about 1030:1). extract() never writes more than the size in the directory.
struct ZipEntry {
    std::string name;  // bytes of the ZIP name (UTF-8 in practice), a directory ends with "/"
    uint64_t size = 0, csize = 0;
    uint32_t crc = 0;
    uint16_t method = 0;
    uint64_t offset = 0;  // offset of the local header
    bool dir = false;
};

// True if a ZIP name is safe to join to a destination folder.
// Refused: empty name, absolute path, ":" (drive letter, "sdmc:/"), backslash (it is not a separator in ZIP), NUL,
// and the parts "", "." and ".." ("a//b" has an empty part). One trailing "/" is allowed.
// open() accepts "dir/" and "dir" in the same ZIP (the names differ). The caller must handle this conflict.
bool zipNameIsSafe(const std::string& name);

struct ZipEnd;
struct ZipScan;

class ZipReader {
public:
    ZipReader() = default;
    ~ZipReader() { close(); }
    ZipReader(const ZipReader&) = delete;
    ZipReader& operator=(const ZipReader&) = delete;

    // Reads and checks the whole central directory. On failure error() says why and entries() is empty.
    // All names are safe and unique when it succeeds.
    bool open(const std::string& path);
    const std::vector<ZipEntry>& entries() const { return list; }

    // Writes one file entry to destPath. The folder of destPath must exist.
    // keepGoing is checked for each 64 KiB chunk (it can be empty). Returns "" on success, else an error.
    // On error the partial output file is removed.
    std::string extract(const ZipEntry& e, const std::string& destPath, std::function<bool()> keepGoing);
    std::string error() const { return err; }

private:
    FILE* f = nullptr;
    long fileSize = 0;
    uint64_t cdStart = 0;  // offset of the central directory
    std::vector<ZipEntry> list;
    std::string err;

    void close();
    std::string load(const std::string& path);
    std::string findEnd(ZipEnd& end);
    std::string readCentral(const ZipEnd& end);
    std::string readRecord(const ZipEnd& end, ZipScan& scan);
    std::string dataStart(const ZipEntry& e, uint64_t& start);
};
