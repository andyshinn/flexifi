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
[env:example]
platform = espressif32
board = esp32dev
framework = arduino
lib_deps = file://$package
INI
# PlatformIO finds a sketch only directly in the source folder, so build them one by one.
for example in "$work"/library/arduino/examples/*/; do
    echo "== $(basename "$example")"
    PLATFORMIO_SRC_DIR=$example ${PIO:-pio} run -d "$work"
done
