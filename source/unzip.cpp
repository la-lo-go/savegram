#include "unzip.hpp"

#include <zlib.h>

#include <algorithm>
#include <set>

static const size_t CHUNK = 64 * 1024;
static const size_t END_SIZE = 22, CENTRAL_SIZE = 46, LOCAL_SIZE = 30;
static const uint32_t SIG_LOCAL = 0x04034B50, SIG_CENTRAL = 0x02014B50, SIG_END = 0x06054B50, SIG_LOCATOR = 0x07064B50;
static const size_t MAX_ENTRIES = 10000;
static const uint64_t MAX_TOTAL = 1ull << 30;
static const uint16_t FLAGS_ENCRYPTED = 0x2041;  // bit 0 (encrypted), bit 6 (strong), bit 13 (masked headers)

static const char* const CORRUPT = "corrupt ZIP file: bad central directory";
static const char* const TRUNCATED = "truncated ZIP file: the data stops early";
static const char* const CANCELLED = "cancelled";
static const char* const CRC_ERROR = "CRC mismatch: the data in the ZIP is damaged";
static const char* const WRITE_ERROR = "cannot write the output file (disk full?)";

struct ZipEnd {
    uint16_t disk, cdDisk, countDisk, count;
    uint32_t cdSize, cdOffset;
    long pos;  // offset of the end record
};
struct ZipScan {
    uint64_t total = 0, consumed = 0;
    std::set<std::string> names;
};

static uint16_t le16(const uint8_t* p) { return p[0] | p[1] << 8; }
static uint32_t le32(const uint8_t* p) { return le16(p) | uint32_t(le16(p + 2)) << 16; }
static bool readAt(FILE* f, uint64_t off, void* buf, size_t n) {
    return fseek(f, long(off), SEEK_SET) == 0 && fread(buf, 1, n, f) == n;
}
static bool stopped(const std::function<bool()>& keepGoing) { return keepGoing && !keepGoing(); }

bool zipNameIsSafe(const std::string& n) {
    if (n.empty() || n[0] == '/') return false;
    if (n.find_first_of(std::string("\\:\0", 3)) != std::string::npos) return false;
    for (size_t start = 0; start < n.size();) {
        size_t end = std::min(n.find('/', start), n.size());
        std::string part = n.substr(start, end - start);
        if (part.empty() || part == "." || part == "..") return false;
        start = end + 1;
    }
    return true;
}

// ---- open: end record, central directory ----

static bool isZip64End(FILE* f, const ZipEnd& e) {
    uint8_t loc[4];
    if (e.pos >= 20 && readAt(f, e.pos - 20, loc, 4) && le32(loc) == SIG_LOCATOR) return true;
    return e.count == 0xFFFF || e.countDisk == 0xFFFF || e.cdSize == 0xFFFFFFFF || e.cdOffset == 0xFFFFFFFF;
}

static std::string checkEnd(FILE* f, const ZipEnd& e) {
    if (isZip64End(f, e)) return "ZIP64 is not supported";
    if (e.disk || e.cdDisk || e.countDisk != e.count) return "multi-disk ZIP is not supported";
    if (e.count > MAX_ENTRIES) return "too many entries in the ZIP (more than 10000)";
    if (uint64_t(e.cdOffset) + e.cdSize > uint64_t(e.pos)) return CORRUPT;
    return "";
}

std::string ZipReader::findEnd(ZipEnd& end) {
    long tail = std::min<long>(fileSize, long(END_SIZE) + 0xFFFF);  // the end record plus the longest comment
    long base = fileSize - tail;
    std::vector<uint8_t> b(tail);
    if (!readAt(f, base, b.data(), tail)) return "cannot read the ZIP file";
    for (long i = tail - long(END_SIZE); i >= 0; i--) {
        const uint8_t* p = &b[i];
        // The comment must end exactly at the end of the file. This skips a fake record inside a comment.
        if (le32(p) != SIG_END || size_t(i) + END_SIZE + le16(p + 20) != size_t(tail)) continue;
        end = {le16(p + 4), le16(p + 6), le16(p + 8), le16(p + 10), le32(p + 12), le32(p + 16), base + i};
        return "";
    }
    return "not a ZIP file (no end record)";
}

static void fillEntry(ZipEntry& e, const uint8_t* h) {
    e.method = le16(h + 10), e.crc = le32(h + 16), e.csize = le32(h + 20), e.size = le32(h + 24), e.offset = le32(h + 42);
    e.dir = !e.name.empty() && e.name.back() == '/';
}

static std::string checkFeatures(const ZipEntry& e, uint16_t flags, uint16_t disk) {
    if (e.csize == 0xFFFFFFFF || e.size == 0xFFFFFFFF || e.offset == 0xFFFFFFFF || disk == 0xFFFF) return "ZIP64 is not supported";
    if (disk != 0) return "multi-disk ZIP is not supported";
    if (flags & FLAGS_ENCRYPTED) return "encrypted ZIP files are not supported";
    if (e.method != 0 && e.method != 8) return "unsupported compression method " + std::to_string(e.method);
    return "";
}

static std::string checkLayout(const ZipEntry& e, uint32_t cdOffset) {
    if (e.method == 0 && e.csize != e.size) return CORRUPT;
    if (e.offset + LOCAL_SIZE + e.csize > cdOffset) return CORRUPT;  // the data must be before the central directory
    return "";
}

static std::string checkScan(const ZipEntry& e, ZipScan& scan) {
    if (!zipNameIsSafe(e.name)) return "unsafe name in the ZIP: " + e.name.substr(0, 60);
    if (!scan.names.insert(e.name).second) return "duplicate name in the ZIP: " + e.name.substr(0, 60);
    scan.total += e.size;
    return scan.total > MAX_TOTAL ? "the ZIP is too large when unpacked (more than 1 GiB)" : "";
}

std::string ZipReader::readRecord(const ZipEnd& end, ZipScan& scan) {
    uint8_t h[CENTRAL_SIZE];
    if (scan.consumed + CENTRAL_SIZE > end.cdSize || fread(h, 1, CENTRAL_SIZE, f) != CENTRAL_SIZE || le32(h) != SIG_CENTRAL) return CORRUPT;
    size_t n = le16(h + 28), skip = le16(h + 30) + le16(h + 32);  // the name, then the extra field and the comment
    scan.consumed += CENTRAL_SIZE + n + skip;
    ZipEntry e;
    e.name.resize(n);
    if (scan.consumed > end.cdSize || fread(&e.name[0], 1, n, f) != n || fseek(f, long(skip), SEEK_CUR) != 0) return CORRUPT;
    fillEntry(e, h);
    std::string r = checkFeatures(e, le16(h + 8), le16(h + 34));
    if (r.empty()) r = checkLayout(e, end.cdOffset);
    if (r.empty()) r = checkScan(e, scan);
    if (r.empty()) list.push_back(std::move(e));
    return r;
}

std::string ZipReader::readCentral(const ZipEnd& end) {
    if (fseek(f, long(end.cdOffset), SEEK_SET) != 0) return CORRUPT;
    ZipScan scan;
    cdStart = end.cdOffset;
    for (unsigned i = 0; i < end.count; i++) {
        std::string r = readRecord(end, scan);
        if (!r.empty()) return r;
    }
    return scan.consumed == end.cdSize ? "" : CORRUPT;  // more records than the count says
}

std::string ZipReader::load(const std::string& path) {
    f = fopen(path.c_str(), "rb");
    if (!f) return "cannot open " + path;
    if (fseek(f, 0, SEEK_END) != 0 || (fileSize = ftell(f)) < 0) return "cannot read the size of " + path;
    if (int64_t(fileSize) > 0xFFFFFFFFll) return "the file is bigger than 4 GiB (ZIP64 is not supported)";
    if (fileSize < long(END_SIZE)) return "not a ZIP file";
    ZipEnd end;
    std::string r = findEnd(end);
    if (r.empty()) r = checkEnd(f, end);
    if (r.empty()) r = readCentral(end);
    return r;
}

void ZipReader::close() {
    if (f) fclose(f);
    f = nullptr;
}

bool ZipReader::open(const std::string& path) {
    close();
    list.clear();
    err = load(path);
    if (!err.empty()) close(), list.clear();
    return err.empty();
}

// ---- extract ----

struct Sink {
    FILE* out;
    uint32_t crc = 0;
    uint64_t written = 0;
    bool put(const uint8_t* p, size_t n) {
        crc = crc32(crc, p, n);
        written += n;
        return fwrite(p, 1, n, out) == n;
    }
};

static std::string copyStored(FILE* in, uint64_t left, Sink& sink, const std::function<bool()>& keepGoing) {
    std::vector<uint8_t> buf(CHUNK);
    while (left > 0) {
        if (stopped(keepGoing)) return CANCELLED;
        size_t n = std::min<uint64_t>(left, CHUNK);
        if (fread(buf.data(), 1, n, in) != n) return TRUNCATED;
        if (!sink.put(buf.data(), n)) return WRITE_ERROR;
        left -= n;
    }
    return "";
}

static bool refill(FILE* in, uint64_t& left, std::vector<uint8_t>& src, z_stream& z) {
    size_t n = std::min<uint64_t>(left, CHUNK);
    if (n == 0 || fread(src.data(), 1, n, in) != n) return false;
    z.next_in = src.data();
    z.avail_in = n;
    left -= n;
    return true;
}

// Inflates one chunk of output. The output must not pass the size of the directory (a bomb can lie).
static std::string inflateChunk(z_stream& z, std::vector<uint8_t>& dst, uint64_t size, Sink& sink, int& rc) {
    z.next_out = dst.data();
    z.avail_out = CHUNK;
    rc = inflate(&z, Z_NO_FLUSH);
    if (rc == Z_BUF_ERROR) return TRUNCATED;  // no input is left and zlib can make no progress
    if (rc != Z_OK && rc != Z_STREAM_END) return "corrupt ZIP file: bad compressed data";
    size_t have = CHUNK - z.avail_out;
    if (sink.written + have > size) return "size mismatch: the data is bigger than the ZIP directory says";
    return sink.put(dst.data(), have) ? "" : WRITE_ERROR;
}

static std::string inflateTo(FILE* in, uint64_t left, uint64_t size, Sink& sink, const std::function<bool()>& keepGoing) {
    z_stream z{};
    if (inflateInit2(&z, -MAX_WBITS) != Z_OK) return "cannot start zlib (out of memory)";
    std::vector<uint8_t> src(CHUNK), dst(CHUNK);
    std::string err;
    int rc = Z_OK;
    while (err.empty() && rc != Z_STREAM_END) {
        if (stopped(keepGoing))
            err = CANCELLED;
        else if (z.avail_in == 0 && left > 0 && !refill(in, left, src, z))  // with no input left, zlib can still have output
            err = TRUNCATED;
        else
            err = inflateChunk(z, dst, size, sink, rc);
    }
    inflateEnd(&z);
    return err;
}

static std::string copyData(FILE* in, const ZipEntry& e, FILE* out, const std::function<bool()>& keepGoing) {
    if (e.csize == 0 && e.size == 0) return e.crc == 0 ? "" : CRC_ERROR;  // an empty file from a writer that writes no deflate stream
    Sink sink{out};
    std::string err = e.method == 0 ? copyStored(in, e.csize, sink, keepGoing) : inflateTo(in, e.csize, e.size, sink, keepGoing);
    if (!err.empty()) return err;
    if (sink.written != e.size) return "size mismatch: the data is smaller than the ZIP directory says";
    return sink.crc == e.crc ? "" : CRC_ERROR;
}

// The local header is only used to find the start of the data. Its sizes can be zero (data descriptor).
std::string ZipReader::dataStart(const ZipEntry& e, uint64_t& start) {
    uint8_t h[LOCAL_SIZE];
    if (!readAt(f, e.offset, h, LOCAL_SIZE)) return TRUNCATED;
    if (le32(h) != SIG_LOCAL) return "corrupt ZIP file: bad local header";
    start = e.offset + LOCAL_SIZE + le16(h + 26) + le16(h + 28);
    if (start > uint64_t(fileSize) || e.csize > uint64_t(fileSize) - start) return TRUNCATED;
    return start + e.csize > cdStart ? "corrupt ZIP file: the data overlaps the central directory" : "";
}

std::string ZipReader::extract(const ZipEntry& e, const std::string& destPath, std::function<bool()> keepGoing) {
    if (!f) return "no ZIP file is open";
    if (e.dir) return "cannot extract a directory entry";
    uint64_t start = 0;
    std::string r = dataStart(e, start);
    if (!r.empty()) return r;
    FILE* out = fopen(destPath.c_str(), "wb");
    if (!out) return "cannot create the output file " + destPath;
    r = fseek(f, long(start), SEEK_SET) == 0 ? copyData(f, e, out, keepGoing) : TRUNCATED;
    if (fclose(out) != 0 && r.empty()) r = WRITE_ERROR;
    if (!r.empty()) remove(destPath.c_str());
    return r;
}
