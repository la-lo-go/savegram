# Web setup request parser test.
set -e
$CXX tests/web/test.cpp source/webparse.cpp -o "$T/web_test"
"$T/web_test"
