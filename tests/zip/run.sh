# ZipWriter test: builds ZIP files with source/zip.cpp and checks them with Python zipfile.
set -e
R=$(pwd)
D="$T/zip"
mkdir -p "$D/in/sub/dir"
$CXX tests/zip/harness.cpp source/zip.cpp -lz -o "$D/h"
cd "$D/in"
: > empty.bin
head -c 65536 /dev/urandom > exact64k.bin
head -c 3000000 /dev/urandom > sub/dir/big.bin
yes "save data line" | head -c 500000 > progreso.dat
# Names in the ZIP have a "Game [User]" folder.
"$D/h" "$D/out.zip" "Zelda [Usuario]/empty.bin" empty.bin "Zelda [Usuario]/exact64k.bin" exact64k.bin \
    "Mario Kart 8 Deluxe [Usuario]/sub/dir/big.bin" sub/dir/big.bin "Pokémon Púrpura [Niño]/progreso.dat" progreso.dat
# A single save has the files at the root of the ZIP. This tests ZipWriter only, not the layout code in backup.cpp.
"$D/h" "$D/single.zip" empty.bin empty.bin sub/dir/big.bin sub/dir/big.bin progreso.dat progreso.dat
python3 -I "$R/tests/zip/check.py" "$D"
