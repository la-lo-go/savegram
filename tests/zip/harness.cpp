#include "zip.hpp"
#include <cstdio>
// usage: harness out.zip name1 src1 name2 src2 ...
int main(int argc, char** argv) {
    ZipWriter z;
    if (!z.open(argv[1])) return 2;
    for (int i = 2; i + 1 < argc; i += 2)
        if (!z.addFile(argv[i], argv[i + 1])) return 3;
    return z.close() ? 0 : 4;
}
