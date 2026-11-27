# Restore plan test.
set -e
$CXX tests/restore/test.cpp source/restoreplan.cpp -o "$T/restore_test"
timeout 60 "$T/restore_test"
