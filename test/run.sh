#!/usr/bin/env bash
# Builds and runs the host tests (plain C, no ESP-IDF needed).
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
OUT="${TMPDIR:-/tmp}/rumble-jungle-test"
mkdir -p "$OUT"

CC_FLAGS=(-std=gnu11 -Wall -Wextra -Werror -g -fsanitize=address,undefined)

${CC:-cc} "${CC_FLAGS[@]}" -I"$ROOT/main" -o "$OUT/test_sonos_xml" \
    "$ROOT/test/test_sonos_xml.c" "$ROOT/main/sonos_xml.c"
"$OUT/test_sonos_xml"

# song_parse.c reads JSON with cJSON, which the firmware gets from ESP-IDF.
# Use that copy if ESP-IDF is installed, else fetch the same library.
CJSON_VERSION="v1.7.19"
CJSON="${CJSON_DIR:-}"
for dir in "${IDF_PATH:-}/components/json/cJSON" "$HOME/esp/esp-idf/components/json/cJSON"; do
    [ -z "$CJSON" ] && [ -f "$dir/cJSON.c" ] && CJSON="$dir"
done
if [ -z "$CJSON" ]; then
    CJSON="$OUT/cJSON-$CJSON_VERSION"
    if [ ! -f "$CJSON/cJSON.c" ]; then
        echo "Downloading cJSON $CJSON_VERSION"
        mkdir -p "$CJSON"
        for f in cJSON.c cJSON.h; do
            curl -fsSL -o "$CJSON/$f" \
                "https://raw.githubusercontent.com/DaveGamble/cJSON/$CJSON_VERSION/$f"
        done
    fi
fi

# Not our code: built without warnings
${CC:-cc} -std=gnu11 -w -g -fsanitize=address,undefined -c -o "$OUT/cJSON.o" "$CJSON/cJSON.c"
${CC:-cc} "${CC_FLAGS[@]}" -I"$ROOT/main" -I"$CJSON" -o "$OUT/test_song_parse" \
    "$ROOT/test/test_song_parse.c" "$ROOT/main/song_parse.c" "$OUT/cJSON.o"
"$OUT/test_song_parse"
