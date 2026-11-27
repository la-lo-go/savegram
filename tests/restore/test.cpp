#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

#include "restoreplan.hpp"

static int fails = 0, checks = 0;
#define CHECK(c) do { checks++; if (!(c)) { fails++; printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)

static std::vector<ZipEntry> mk(std::initializer_list<const char*> names) {
    std::vector<ZipEntry> v;
    for (const char* n : names) {
        ZipEntry e;
        e.name = n;
        e.dir = e.name.back() == '/';
        e.size = e.dir ? 0 : 10;
        v.push_back(e);
    }
    return v;
}

static void names() {
    CHECK(safeName("A:b/c*d?") == "A_b_c_d_");
    CHECK(saveFolderName("Zelda: BotW", "Ana") == "Zelda_ BotW [Ana]/");
    CHECK(hasZipExtension("a.zip") && hasZipExtension("A.ZiP") && !hasZipExtension(".zip") && !hasZipExtension("a.zip.txt"));
    CHECK(!hasZipExtension("") && !hasZipExtension("zip"));
}

static void classify() {
    CHECK(multiFolders(mk({"save.dat", "d/x"})).empty());                      // JKSV root layout
    CHECK(multiFolders(mk({})).empty());                                       // no entries
    auto m = mk({"Game A [Ana]/", "Game A [Ana]/s.dat", "Game B [Bo]/x/y"});
    auto f = multiFolders(m);
    CHECK(f.size() == 2 && f[0] == "Game A [Ana]/" && f[1] == "Game B [Bo]/");
    CHECK(multiFolders(mk({"Game A [Ana]/s", "loose.dat"})).empty());          // one entry outside
    CHECK(multiFolders(mk({"Game A [Ana]"})).empty());                          // a file with a folder-like name
    CHECK(multiFolders(mk({"Saves/s.dat"})).empty());                           // folder without " [...]"
    CHECK(multiFolders(mk({" [Ana]/s"})).empty());                              // no game part
    CHECK(multiFolders(mk({"Game [ ]/s"})).size() == 1);
    CHECK(multiFolders(mk({"Game []/s"})).empty());                             // empty user part
    CHECK(multiFolders(mk({"Game [Ana]x/s"})).empty());                         // does not end with "]"
    CHECK(multiFolders(mk({"Game [Demo] [Ana]/s"})).size() == 1);
    CHECK(multiFolders(mk({"Game A [Ana]/s", "Game A [Ana] (2)/s"})).size() == 2);  // the counter of a duplicate name
    CHECK(multiFolders(mk({"Game A [Ana] (x)/s"})).empty());
    CHECK(multiFolders(mk({"Game A (2)/s"})).empty());
}

static void pick() {
    std::vector<std::string> f{"A [x]/", "B [y]/", "C [z]/"};
    CHECK(pickFolder(f, "B [y]/") == 1);
    CHECK(pickFolder(f, "D [y]/") == 0);
    CHECK(pickFolder({}, "B [y]/") == 0);
}

static void plans() {
    RestorePlan p;
    auto e = mk({"a/b/c.dat", "a/", "top.dat", "z/"});
    CHECK(buildPlan(e, "", p).empty());
    CHECK(p.files.size() == 2 && p.files[0].path == "a/b/c.dat" && p.files[1].path == "top.dat" && p.bytes == 20);
    CHECK(p.dirs.size() == 3 && p.dirs[0] == "a" && p.dirs[1] == "a/b" && p.dirs[2] == "z");  // parents first, once

    auto m = mk({"G [U]/", "G [U]/s/1.dat", "H [U]/2.dat", "G [U]/3.dat", "G [U] (2)/4.dat"});
    CHECK(buildPlan(m, "G [U]/", p).empty());
    CHECK(p.files.size() == 2 && p.files[0].path == "s/1.dat" && p.files[1].path == "3.dat");  // no other folder
    CHECK(p.dirs.size() == 1 && p.dirs[0] == "s");

    CHECK(buildPlan(mk({"a", "a/b"}), "", p) != "");           // file, then folder with the same name
    CHECK(buildPlan(mk({"a/b", "a"}), "", p) != "");           // folder, then file
    CHECK(buildPlan(mk({"a/", "a"}), "", p) != "");            // "dir/" and "dir" in one ZIP
    CHECK(buildPlan(mk({"a", "a/"}), "", p) != "");
    CHECK(buildPlan(mk({"a/x", "A"}), "", p) != "");           // case
    CHECK(buildPlan(mk({"a.dat", "A.DAT"}), "", p) != "");     // case, two files
    CHECK(buildPlan(mk({"a/x", "A/y"}), "", p) != "");         // folders that differ in case: refused
    CHECK(buildPlan(mk({"a/b/x", "a/B/y"}), "", p) != "");     // any part of the path
    CHECK(buildPlan(mk({"a/b/x", "a/b/y"}), "", p).empty() && p.dirs.size() == 2);  // same letters: fine
    CHECK(buildPlan(mk({"a/", "a/"}), "", p).empty());         // a repeated folder is fine
    CHECK(buildPlan(mk({}), "", p).empty() && p.files.empty() && p.dirs.empty());
    CHECK(buildPlan(mk({"G [U]/"}), "G [U]/", p).empty() && p.files.empty());
    CHECK(buildPlan(mk({"G [U]/a", "G [U]/a/b"}), "G [U]/", p) != "");  // conflict after the strip
    CHECK(buildPlan(mk({"G [U]/a", "H [U]/a/b"}), "G [U]/", p).empty());  // the other folder is not seen

    std::vector<ZipEntry> big = mk({"x"});
    big[0].name = std::string(501, 'n');
    CHECK(buildPlan(big, "", p) != "");
    big[0].name = std::string(500, 'n');
    CHECK(buildPlan(big, "", p).empty());
}

static void limits() {
    const uint64_t K = 1024;
    CHECK(commitLimit(0) == 64 * K);                    // unknown
    CHECK(commitLimit(-5) == 64 * K);
    CHECK(commitLimit(1) == 1);                         // known journals give a limit below them
    CHECK(commitLimit(2) == 1);
    CHECK(commitLimit(4 * K) == 2 * K);
    CHECK(commitLimit(128 * K) == 64 * K);
    CHECK(commitLimit(128 * K + 1) == 64 * K + 1);
    CHECK(commitLimit(512 * K) == 448 * K);
    CHECK(commitLimit(INT64_MAX) == uint64_t(INT64_MAX) - 64 * K);
    for (int64_t j = 2; j < 400 * int64_t(K); j += 997)  // never the whole journal, and not less than half of it
        CHECK(commitLimit(j) >= uint64_t(j) / 2 && commitLimit(j) < uint64_t(j));
}

int main() {
    names();
    classify();
    pick();
    plans();
    limits();
    printf("%d checks, %d failed\n", checks, fails);
    return fails != 0;
}
