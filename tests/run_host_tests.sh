#!/usr/bin/env bash
# ROMstream host tests (verification layer 1: host / mock EEPROM only,
# no Arduino core, no hardware). Also checks that an oversized
# FixedRecord and a non-trivially-copyable payload are rejected at
# compile time.
set -euo pipefail
cd "$(dirname "$0")/.."
CXX="${CXX:-g++}"
CXXFLAGS="-std=c++11 -Wall -Wextra -Werror -O1 -Isrc"
if [ "${ROMSTREAM_SANITIZE:-0}" = "1" ]; then
  CXXFLAGS="$CXXFLAGS -fsanitize=address,undefined -fno-sanitize-recover=all"
fi
OUT="$(mktemp -d)"
trap 'rm -rf "$OUT"' EXIT
"$CXX" $CXXFLAGS tests/host_test.cpp -o "$OUT/host_test"
"$OUT/host_test"
for f in tests/compile_fail/*.cpp; do
  if "$CXX" $CXXFLAGS -c "$f" -o "$OUT/compile_fail.o" 2>"$OUT/compile_fail.log"; then
    echo "FAIL: $f compiled but must not" >&2
    exit 1
  fi
  echo "compile-fail check passed: $f rejected"
done
