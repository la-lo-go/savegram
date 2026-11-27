# ZipReader test: needs python3 and the Info-ZIP "zip" tool for the fixtures.
set -e
python3 -I tests/unzip/gen.py "$T/unzip_fx"
$CXX tests/unzip/test.cpp source/unzip.cpp source/zip.cpp -lz -o "$T/unzip_test"
"$T/unzip_test" "$T/unzip_fx" "$T/unzip_scratch"
