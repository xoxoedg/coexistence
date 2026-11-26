#! /bin/bash
set -euo pipefail
EXPECTED_PAGES=100
FILE=/proc/sys/vm/nr_hugepages

if [[ $EUID -ne 0 ]]; then
    echo "no root user" >&2
    exit 1
fi

echo $EXPECTED_PAGES > $FILE
ACTUAL_PAGES=$(cat $FILE)
if [[ $EXPECTED_PAGES -ne $ACTUAL_PAGES ]]; then
    echo "Only $ACTUAL_PAGES reserved" >&2
    exit 1
fi

echo "Reserved $ACTUAL_PAGES"
exit 0


