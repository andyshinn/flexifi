#!/bin/bash
# Build every Arduino example from a packed library, so that nothing comes from the repository.
# Usage: tools/build_arduino_examples.sh Flexifi-2.0.0.tar.gz
# PIO is the PlatformIO command, "pio" by default.
set -euo pipefail

package=$(cd "$(dirname "$1")" && pwd)/$(basename "$1")
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT

mkdir "$work/library"
tar -xzf "$package" -C "$work/library"
cat > "$work/platformio.ini" <<INI
[platformio]
src_dir = library/arduino/examples
build_cache_dir = cache

[env]
platform = espressif32
board = esp32dev
framework = arduino
lib_deps = file://$package
INI
for example in "$work"/library/arduino/examples/*/; do
    name=$(basename "$example")
    printf '\n[env:%s]\nbuild_src_filter = +<%s/>\n' "$name" "$name" >> "$work/platformio.ini"
done
${PIO:-pio} run -d "$work"
