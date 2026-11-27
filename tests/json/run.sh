# JSON parser and Telegram update parser test.
set -e
$CXX tests/json/test.cpp source/json.cpp source/updates.cpp -o "$T/json_test"
"$T/json_test"
