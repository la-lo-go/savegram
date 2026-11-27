// Native test of source/unzip.cpp (ZipReader).
// usage: test FIXTURE_DIR SCRATCH_DIR     (FIXTURE_DIR comes from gen.py)
//
// ALL THE WAYS THE READER CAN FAIL (written before the code, and each one has a test below)
//
// A. File and I/O errors
//  A1  The path does not exist.                       A2  The path is a directory.
//  A3  The file is empty or smaller than 22 bytes.    A4  A read or seek fails in the middle of a file.
//  A5  The output path cannot be written (no folder, no rights, disk full: fwrite/fclose result is checked).
//  A6  Calling open() again after a failure leaves no old entries. extract() on a directory entry fails.
// B. End of central directory (EOCD)
//  B1  The file is not a ZIP (random bytes, no signature).
//  B2  The EOCD is further than 64 KiB + 22 bytes from the end.
//  B3  The comment length does not fit the file. A fake EOCD signature inside the comment must not fool the reader.
//  B4  Valid ZIP comments (empty, short, 65535 bytes) must work.
//  B5  Central directory offset or size is outside the file, or overlaps the EOCD.
//  B6  The entry count does not match the central directory (more or fewer records).
// C. Central directory records
//  C1  Bad record signature.                           C2  A name length goes past the end of the directory.
//  C3  A local header offset is outside the file.      C4  The compressed size goes past the data area.
//  C5  Stored entry with csize != size.
// D. Refused features
//  D1  ZIP64: EOCD with 0xFFFF / 0xFFFFFFFF values, ZIP64 locator, entry sizes or offset 0xFFFFFFFF.
//  D2  Encryption (flag bit 0, and strong encryption).
//  D3  Methods other than 0 and 8 (1, 6, 9, 12, 14, 93, 99).
//  D4  Multi-disk archive (EOCD disk, central directory disk, disk entry counts, entry disk).
//  D5  More than 10000 entries (10000 is allowed).
// E. Hostile sizes (zip bombs)
//  E1  Total uncompressed size over 1 GiB (many entries, or one entry). Exactly 1 GiB is allowed.
//  E2  There is NO ratio limit: deflate of zeros is about 1030:1, so a real save with 2 MiB or more of zeros must work.
//      A ZIP from SaveGram and from Python with a 4 MiB file of zeros, and a 60 MiB zeros entry, open and round-trip.
//  E3  A lying directory: a stream of 60 MiB that the directory calls 1000 bytes. extract() stops at the declared size.
//  E4  The size in the directory is smaller or larger than the real data.
//  E5  Offsets and sizes near the 32-bit limit (0xFFFFFFFE): no overflow, a clear error.
//  E6  Two entries that share one data block: allowed, but each size counts in the 1 GiB total (a shared bomb is refused).
// F. Hostile names
//  F1  Absolute path, ":" anywhere ("C:x", "sdmc:/x", "a/b:c"), ".." in any place, empty name, "a//b", "." parts, NUL, backslash.
//  F2  Duplicate names. "dir/" and "dir" are different names: open() accepts both (the caller must handle it).   F3  Safe names are accepted: "..hidden", "a..b/c...d", UTF-8, "dir/".
// G. Extraction
//  G1  Local header: bad signature, name/extra lengths that push the data past the end of the file.
//  G2  CRC mismatch (deflate and stored). The partial output file is removed.
//  G3  Corrupt deflate data. Truncated deflate data (the compressed data stops early).
//  G4  Cancel (keepGoing returns false) stops the work and removes the output file. An empty keepGoing works.
//  G5  The sizes in the local header are wrong or zero (data descriptor, flag bit 3): they must be ignored.
//  G6  Empty files: stored, deflate with a stream, deflate with csize 0 and size 0 (accepted, empty output).
//  G8  Local header data that overlaps the central directory (extra length too big). A forged ZipEntry with huge numbers.
//  G9  A minizip style local header: ZIP64 extra field and sizes 0xFFFFFFFF while the central sizes are normal.
//  G7  Extra fields in the local and central headers must not break the data offset.
// H. Compatibility: files from SaveGram (ZipWriter), Python zipfile (deflate, stored, no-seek descriptors,
//     extra fields, comments), Info-ZIP (files and pipe with descriptors). The bytes must be equal.

#include "unzip.hpp"
#include "zip.hpp"

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>

namespace fs = std::filesystem;
static std::string FX, SCR;
static int fails = 0, checks = 0;

static void check(bool ok, const std::string& what) {
    checks++;
    if (!ok) fails++, printf("FAIL: %s\n", what.c_str());
}
static bool has(const std::string& s, const char* part) { return s.find(part) != std::string::npos; }
static std::string slurp(const std::string& p) {
    std::ifstream f(p, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(f), {});
}
static bool exists(const std::string& p) { return fs::exists(fs::u8path(p)); }

// open() must fail and the error must contain `part`
static void refuse(const char* zip, const char* part) {
    ZipReader r;
    bool ok = r.open(FX + "/" + zip);
    check(!ok && has(r.error(), part) && r.entries().empty(), std::string(zip) + " -> refuse (" + part + "), got: " + (ok ? "opened" : r.error()));
}
static void accept(const char* zip, size_t count) {
    ZipReader r;
    bool ok = r.open(FX + "/" + zip);
    check(ok && r.entries().size() == count, std::string(zip) + " -> opens with " + std::to_string(count) + " entries, got: " + r.error());
}

static std::string out(const char* tag, const std::string& name = "x.out") {
    fs::path p = fs::u8path(SCR + "/" + tag + "/" + name);
    fs::create_directories(p.parent_path());
    return p.u8string();
}
static const ZipEntry* find(const ZipReader& r, const std::string& name) {
    for (const auto& e : r.entries())
        if (e.name == name) return &e;
    return nullptr;
}
// extract the first file entry and return its error
static std::string extractFirst(const char* zip, const char* tag, std::function<bool()> go = nullptr) {
    ZipReader r;
    if (!r.open(FX + "/" + zip)) return "OPEN FAILED: " + r.error();
    for (const auto& e : r.entries())
        if (!e.dir) {
            std::string dest = out(tag);
            std::string err = r.extract(e, dest, go);
            check(err.empty() || !exists(dest), std::string(zip) + ": partial file must be removed");
            return err;
        }
    return "NO FILE ENTRY";
}
static void extractFails(const char* zip, const char* part) {
    std::string err = extractFirst(zip, zip);
    check(has(err, part), std::string(zip) + " -> extract error (" + part + "), got: '" + err + "'");
}

// open a ZIP and compare every file entry with the file of the same name in `expected`
static void roundTrip(const char* zip, const std::string& expected, size_t files, const char* tag = nullptr) {
    ZipReader r;
    std::string path = zip[0] == '/' ? zip : FX + "/" + zip;
    check(r.open(path), std::string(zip) + " opens: " + r.error());
    size_t n = 0;
    for (const auto& e : r.entries()) {
        if (e.dir) continue;
        n++;
        std::string dest = out(tag ? tag : zip, e.name);
        std::string err = r.extract(e, dest, nullptr);
        check(err.empty() && slurp(dest) == slurp(expected + "/" + e.name) && !slurp(dest).empty() == (e.size > 0),
              std::string(zip) + ": " + e.name + " content equal. " + err);
        check(e.size == slurp(dest).size(), std::string(zip) + ": " + e.name + " size field");
    }
    check(n == files, std::string(zip) + ": " + std::to_string(n) + " file entries, want " + std::to_string(files));
}

static void testIo() {
    ZipReader r;
    check(!r.open(FX + "/missing.zip") && has(r.error(), "cannot open"), "A1 missing file: " + r.error());
    check(!r.open(FX) && !r.error().empty(), "A2 directory path: " + r.error());  // fopen on a directory may work
    refuse("bad_zero_bytes.zip", "not a ZIP");
    refuse("bad_tiny.zip", "not a ZIP");
    // A5: destination in a missing folder
    ZipReader z;
    check(z.open(FX + "/py_stored.zip"), "A5 setup");
    const ZipEntry* e = find(z, "root.txt");
    check(e && has(z.extract(*e, SCR + "/no_such_dir/x/y.out", nullptr), "cannot"), "A5 missing output folder");
    // A6: a failed open clears the old entries; a dir entry cannot be extracted
    check(!z.open(FX + "/missing.zip") && z.entries().empty(), "A6 entries cleared after a failed open");
    check(z.open(FX + "/py_stored.zip") && z.open(FX + "/py_deflate.zip") && z.entries().size() == 7, "A6 open twice");
    const ZipEntry* d = find(z, "dir/");
    check(d && d->dir && has(z.extract(*d, out("dirx"), nullptr), "directory"), "A6 extract of a directory entry");
    // A5/A6: the output file already exists: it is replaced
    std::ofstream(out("exist")) << "old old old old old old old old old old old old";
    e = find(z, "root.txt");
    check(e && z.extract(*e, out("exist"), nullptr).empty() && slurp(out("exist")) == "root file\n", "existing output is replaced");
    // A4: the file is cut after open (read fails or is short)
    std::string cut = SCR + "/cut.zip";
    fs::copy_file(fs::u8path(FX + "/py_stored.zip"), fs::u8path(cut), fs::copy_options::overwrite_existing);
    ZipReader c;
    check(c.open(cut), "A4 setup");
    fs::resize_file(fs::u8path(cut), 100);
    const ZipEntry* big = find(c, "a/b/c.dat");
    check(big && has(c.extract(*big, out("cut"), nullptr), "truncated") && !exists(out("cut")), "A4 file cut after open");
}

static void testEocd() {
    refuse("bad_not_zip.zip", "not a ZIP");
    refuse("bad_eocd_far.zip", "not a ZIP");
    refuse("bad_comment_len.zip", "not a ZIP");
    accept("comment_fake_eocd.zip", 1);
    accept("py_comment.zip", 1);
    accept("py_comment_max.zip", 1);
    accept("empty_archive.zip", 0);
    refuse("bad_cd_off_beyond.zip", "corrupt");
    refuse("bad_cd_size_beyond.zip", "corrupt");
    refuse("bad_cd_overlap_eocd.zip", "corrupt");
    refuse("bad_count_more.zip", "corrupt");
    refuse("bad_count_less.zip", "corrupt");
}

static void testCentral() {
    refuse("bad_cd_sig.zip", "corrupt");
    refuse("bad_cd_name_len.zip", "corrupt");
    refuse("bad_offset_beyond.zip", "corrupt");
    refuse("bad_csize_beyond.zip", "corrupt");
    refuse("stored_size_mismatch.zip", "corrupt");
}

static void testRefused() {
    for (const char* z : {"zip64_eocd_count.zip", "zip64_eocd_offset.zip", "zip64_eocd_size.zip", "zip64_locator.zip",
                          "zip64_csize.zip", "zip64_usize.zip", "zip64_offset.zip"})
        refuse(z, "ZIP64");
    refuse("enc_flag.zip", "encrypted");
    refuse("enc_strong.zip", "encrypted");
    for (const char* z : {"method_1.zip", "method_6.zip", "method_9.zip", "method_12.zip", "method_14.zip", "method_93.zip", "method_99.zip"})
        refuse(z, "unsupported compression method");
    for (const char* z : {"multi_disk_eocd.zip", "multi_disk_cd.zip", "multi_disk_count.zip", "multi_disk_entry.zip"})
        refuse(z, "multi-disk");
    refuse("too_many_entries.zip", "too many entries");
    accept("limit_10000.zip", 10000);
}

static void testBombs() {
    refuse("total_over_1gib.zip", "too large");
    refuse("single_over_1gib.zip", "too large");
    accept("total_at_1gib.zip", 2);
    accept("ratio_over_ok.zip", 1);
    check(extractFirst("zeros_real.zip", "zr").empty() && fs::file_size(fs::u8path(out("zr"))) == (60u << 20), "E2 real 60 MiB zeros entry");
    refuse("near_offset.zip", "corrupt");
    refuse("near_csize.zip", "corrupt");
    refuse("near_usize.zip", "too large");
    refuse("shared_bomb.zip", "too large");
    accept("shared_ok.zip", 2);
    accept("name_file_and_dir.zip", 2);
    std::string err = extractFirst("lie_bomb.zip", "lie");
    check(has(err, "size mismatch") && !exists(out("lie")), "E3 lying directory stops at the declared size: " + err);
    extractFails("usize_bigger.zip", "size");
    extractFails("usize_smaller.zip", "size");
}

static void testNames() {
    check(zipNameIsSafe("a/b.txt") && zipNameIsSafe("dir/") && zipNameIsSafe("Zelda [Usuario]/f") && zipNameIsSafe("Pokémon/ñ.dat") &&
              zipNameIsSafe("..hidden") && zipNameIsSafe("a..b/c...d") && zipNameIsSafe("a b/c d.txt"),
          "F3 safe names");
    for (const char* n : {"/abs", "C:/x", "C:x", "a/../b", "../x", "..", "a/..", "a\\b", "..\\x", "", "a//b", "./a", "/", "a/.", ".", "sdmc:/x", "a/b:c"})
        check(!zipNameIsSafe(n), std::string("F1 unsafe name '") + n + "'");
    check(!zipNameIsSafe(std::string("x\0y", 3)), "F1 NUL in name");
    for (const char* k : {"colon_abs", "colon_mid", "abs", "drive", "drive_rel", "dotdot_mid", "dotdot", "dotdot_only", "dotdot_dir", "backslash", "backslash_dotdot",
                          "empty", "doubleslash", "nul", "dot", "slash_only", "dot_end"})
        refuse(("name_" + std::string(k) + ".zip").c_str(), "unsafe name");
    refuse("name_dup.zip", "duplicate");
    accept("name_ok.zip", 5);
}

static void testExtractErrors() {
    extractFails("bad_local_sig.zip", "corrupt");
    extractFails("bad_local_extra_len.zip", "truncated");
    extractFails("crc_bad.zip", "CRC");
    extractFails("crc_bad_stored.zip", "CRC");
    extractFails("inflate_garbage.zip", "corrupt");
    extractFails("inflate_cut.zip", "truncated");
    check(extractFirst("deflate_empty_nodata.zip", "emptyn").empty() && exists(out("emptyn")) && slurp(out("emptyn")).empty(),
          "G6 deflate with csize 0 and size 0 gives an empty file");
    extractFails("bad_local_overlap_cd.zip", "overlaps");
    extractFails("crc_bad_empty.zip", "CRC");
    check(extractFirst("deflate_empty_stream.zip", "emptys").empty() && slurp(out("emptys")).empty(), "G6 empty deflate with a stream");
}

static void testCancel() {
    for (const char* tag : {"cancel", "cancel_stored"}) {
        ZipReader r;
        check(r.open(FX + "/cancel.zip"), "G4 setup");
        const ZipEntry* e = find(r, tag == std::string("cancel") ? "big.dat" : "big_stored.dat");
        int calls = 0;
        std::string err = e ? r.extract(*e, out(tag), [&] { return ++calls < 3; }) : "no entry";
        check(has(err, "cancelled") && calls == 3 && !exists(out(tag)), std::string("G4 cancel stops and removes the file: ") + err + " calls=" + std::to_string(calls));
        std::string ok = e ? r.extract(*e, out(tag), nullptr) : "no entry";
        check(ok.empty() && slurp(out(tag)).size() == e->size, "G4 an empty keepGoing means: go on");
    }
}

static void testCompat() {
    std::string ex = FX + "/expected", src = FX + "/src";
    roundTrip("py_deflate.zip", ex, 6);
    roundTrip("py_stored.zip", ex, 6);
    roundTrip("py_descriptor.zip", ex, 6);
    roundTrip("py_extra.zip", ex, 6);
    roundTrip("infozip.zip", src, 2);
    roundTrip("infozip_stored.zip", src, 1);
    ZipReader r;
    check(r.open(FX + "/infozip_pipe.zip") && r.entries().size() == 1 && r.entries()[0].name == "root.txt", "H Info-ZIP pipe entry");
    std::string err = r.entries().empty() ? "none" : r.extract(r.entries()[0], out("pipe"), nullptr);
    check(err.empty() && slurp(out("pipe")) == "root file\n", "H Info-ZIP pipe content: " + err);
    ZipReader d;  // a data descriptor file: the sizes of the central directory are the true ones
    check(d.open(FX + "/py_descriptor.zip") && find(d, "a/b/c.dat") && find(d, "a/b/c.dat")->size == 1000000 &&
              find(d, "a/b/c.dat")->crc != 0 && find(d, "a/b/c.dat")->method == 8,
          "G5 central directory sizes used");
    // G9: minizip style ZIP64 local header. The central sizes are used.
    ZipReader m;
    check(m.open(FX + "/zip64_local.zip") && m.entries().size() == 1 && m.entries()[0].size == 300000, "G9 open: " + m.error());
    std::string merr = m.entries().empty() ? "none" : m.extract(m.entries()[0], out("z64"), nullptr);
    check(merr.empty() && slurp(out("z64")) == slurp(ex + "/Pokémon Púrpura [Niño]/ñ.dat"), "G9 extract: " + merr);
    // G8: a forged entry with huge numbers must fail without a crash
    ZipEntry forged = m.entries().empty() ? ZipEntry() : m.entries()[0];
    forged.csize = ~0ull - 10;
    check(!m.extract(forged, out("forged"), nullptr).empty() && !exists(out("forged")), "G8 forged csize");
    forged.csize = 5, forged.offset = ~0ull - 3;
    check(!m.extract(forged, out("forged"), nullptr).empty() && !exists(out("forged")), "G8 forged offset");
    // SaveGram: ZipWriter output, with root-style names and nested names
    ZipWriter w;
    check(w.open(SCR + "/savegram.zip"), "H writer open");
    for (const char* n : {"zeros4m.bin", "exact64k.bin", "root.txt", "empty.bin", "a/b/c.dat", "Pokémon Púrpura [Niño]/ñ.dat"})
        check(w.addFile(n, ex + "/" + n), std::string("H writer add ") + n);
    check(w.close(), "H writer close");
    roundTrip((SCR + "/savegram.zip").c_str(), ex, 6, "savegram");
    // Sizes just above a 64 KiB multiple, from Python (several levels) and from ZipWriter (default level)
    std::string ed = FX + "/edge_expected";
    size_t count = 0;
    ZipWriter w2;
    check(w2.open(SCR + "/edge_sg.zip"), "H edge writer open");
    for (const auto& f : fs::directory_iterator(fs::u8path(ed)))
        count++, check(w2.addFile(f.path().filename().u8string(), f.path().u8string()), "H edge writer add");
    check(w2.close(), "H edge writer close");
    roundTrip("edge_py.zip", ed, count, "edge_py");
    roundTrip((SCR + "/edge_sg.zip").c_str(), ed, count, "edge_sg");
    ZipReader s;
    s.open(SCR + "/savegram.zip");
    const ZipEntry* e = find(s, "Pokémon Púrpura [Niño]/ñ.dat");
    check(e && e->size == 300000 && e->method == 8 && !e->dir, "H SaveGram entry fields");
}

int main(int argc, char** argv) {
    if (argc < 3) return 2;
    FX = argv[1], SCR = argv[2];
    fs::remove_all(fs::u8path(SCR));
    fs::create_directories(fs::u8path(SCR));
    testIo(), testEocd(), testCentral(), testRefused(), testBombs(), testNames(), testExtractErrors(), testCancel(), testCompat();
    printf("%d checks, %d failed\n", checks, fails);
    return fails ? 1 : 0;
}
