#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")"
d=$(mktemp -d)
trap 'rm -rf "$d"' EXIT
for test in tsens frame power usb-seq events console; do
    gcc -std=c11 -Wall -Wextra -Werror -Wno-unused-function \
        -fsanitize=address,undefined -fno-sanitize-recover=all \
        "test-$test.c" -o "$d/$test"
    "$d/$test"
done
python3 test-vol3.py
python3 test-gpio.py
