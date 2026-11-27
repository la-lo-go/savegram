"""Checks the ZIP files that harness.cpp made. usage: check.py DIR"""
import sys, zipfile

d = sys.argv[1]
src = {"Zelda [Usuario]/empty.bin": "empty.bin", "Zelda [Usuario]/exact64k.bin": "exact64k.bin",
       "Mario Kart 8 Deluxe [Usuario]/sub/dir/big.bin": "sub/dir/big.bin",
       "Pokémon Púrpura [Niño]/progreso.dat": "progreso.dat"}
z = zipfile.ZipFile(d + "/out.zip")
assert z.testzip() is None, "CRC error"
assert sorted(z.namelist()) == sorted(src), z.namelist()
for n, f in src.items():
    assert z.read(n) == open(d + "/in/" + f, "rb").read(), n

z = zipfile.ZipFile(d + "/single.zip")
assert z.testzip() is None, "CRC error"
names = sorted(z.namelist())
assert names == ["empty.bin", "progreso.dat", "sub/dir/big.bin"], names
assert z.read("sub/dir/big.bin") == open(d + "/in/sub/dir/big.bin", "rb").read()
print("zip: 2 archives, all checks passed")
