#include "zip.hpp"

#include <zlib.h>

#include <ctime>

static const size_t CHUNK = 64 * 1024;
static const uint16_t FLAG_UTF8 = 0x0800, METHOD_DEFLATE = 8, VERSION = 20;

static void put16(std::vector<uint8_t>& b, uint16_t v) { b.insert(b.end(), {uint8_t(v), uint8_t(v >> 8)}); }
static void put32(std::vector<uint8_t>& b, uint32_t v) { put16(b, v), put16(b, v >> 16); }
static bool write(FILE* f, const std::vector<uint8_t>& b) { return fwrite(b.data(), 1, b.size(), f) == b.size(); }

bool ZipWriter::open(const std::string& path) {
    time_t now = time(nullptr);
    tm* t = localtime(&now);
    dosTime = t->tm_hour << 11 | t->tm_min << 5 | t->tm_sec / 2;
    dosDate = (t->tm_year - 80) << 9 | (t->tm_mon + 1) << 5 | t->tm_mday;
    entries.clear();
    return (f = fopen(path.c_str(), "wb")) != nullptr;
}

void ZipWriter::header(std::vector<uint8_t>& b, uint32_t sig, const Entry& e, bool central) {
    put32(b, sig);
    if (central) put16(b, VERSION);  // version made by
    for (uint16_t v : {VERSION, FLAG_UTF8, METHOD_DEFLATE, dosTime, dosDate}) put16(b, v);
    for (uint32_t v : {e.crc, e.csize, e.usize}) put32(b, v);
    put16(b, e.name.size());
    put16(b, 0);  // extra field length
    if (central) {
        for (int i = 0; i < 4; i++) put16(b, 0);  // comment, disk, internal attributes, external (low)
        put16(b, 0);                              // external attributes (high)
        put32(b, e.offset);
    }
    b.insert(b.end(), e.name.begin(), e.name.end());
}

bool ZipWriter::deflateFile(FILE* in, Entry& e) {
    z_stream z{};
    if (deflateInit2(&z, Z_DEFAULT_COMPRESSION, Z_DEFLATED, -MAX_WBITS, 8, Z_DEFAULT_STRATEGY) != Z_OK) return false;
    std::vector<uint8_t> src(CHUNK), dst(CHUNK);
    bool ok = true;
    int flush;
    do {
        if (keepGoing && !keepGoing()) {
            ok = false;
            break;
        }
        size_t n = fread(src.data(), 1, CHUNK, in);
        ok = ok && !ferror(in);
        e.usize += n;
        e.crc = crc32(e.crc, src.data(), n);
        flush = feof(in) || !ok ? Z_FINISH : Z_NO_FLUSH;
        z.next_in = src.data();
        z.avail_in = n;
        do {
            z.next_out = dst.data();
            z.avail_out = CHUNK;
            deflate(&z, flush);
            size_t have = CHUNK - z.avail_out;
            ok = ok && fwrite(dst.data(), 1, have, f) == have;
            e.csize += have;
        } while (z.avail_out == 0);
    } while (flush != Z_FINISH);
    deflateEnd(&z);
    return ok;
}

bool ZipWriter::addFile(const std::string& name, const std::string& srcPath) {
    FILE* in = fopen(srcPath.c_str(), "rb");
    if (!in) return false;
    Entry e{name, 0, 0, 0, uint32_t(ftell(f))};
    std::vector<uint8_t> b;
    header(b, 0x04034b50, e, false);  // sizes are patched after compression
    bool ok = write(f, b) && deflateFile(in, e);
    fclose(in);
    long end = ftell(f);
    b.clear();
    for (uint32_t v : {e.crc, e.csize, e.usize}) put32(b, v);
    ok = ok && fseek(f, e.offset + 14, SEEK_SET) == 0 && write(f, b) && fseek(f, end, SEEK_SET) == 0;
    entries.push_back(e);
    return ok;
}

bool ZipWriter::close() {
    if (!f) return false;
    std::vector<uint8_t> b;
    uint32_t start = ftell(f);
    for (const auto& e : entries) header(b, 0x02014b50, e, true);
    put32(b, 0x06054b50);
    put16(b, 0), put16(b, 0);  // disk numbers
    put16(b, entries.size()), put16(b, entries.size());
    put32(b, b.size() - 12);  // central directory size (without this record's first 12 bytes)
    put32(b, start);
    put16(b, 0);  // comment length
    bool ok = write(f, b) && !ferror(f);  // ferror stays set after any earlier failed write
    ok = fclose(f) == 0 && ok;
    f = nullptr;
    return ok;
}
