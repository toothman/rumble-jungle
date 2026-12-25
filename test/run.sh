#!/usr/bin/env bash
# Builds and runs the host tests (plain C, no ESP-IDF needed).
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
OUT="${TMPDIR:-/tmp}/rumble-jungle-test"
mkdir -p "$OUT"

${CC:-cc} -std=gnu11 -Wall -Wextra -Werror -g -fsanitize=address,undefined \
    -I"$ROOT/main" -o "$OUT/test_sonos_xml" \
    "$ROOT/test/test_sonos_xml.c" "$ROOT/main/sonos_xml.c"
"$OUT/test_sonos_xml"
