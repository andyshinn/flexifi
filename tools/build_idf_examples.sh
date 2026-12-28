#!/bin/bash
# Build the ESP-IDF examples. ESP-IDF must be active (". $IDF_PATH/export.sh").
# Usage: tools/build_idf_examples.sh <target> <new work folder> [component archive]
# Without an archive, they use this checkout. With one, they are copied out of it and use only it.
set -euo pipefail

target=$1
work=$2
package=${3:-}
mkdir "$work"
work=$(cd "$work" && pwd)

if [ -n "$package" ]; then
    # In a project the registry's component is in this folder.
    mkdir -p "$work/managed/andyshinn__flexifi" "$work/examples"
    tar -xzf "$package" -C "$work/managed/andyshinn__flexifi"
    cp -R "$work/managed/andyshinn__flexifi/idf/examples/." "$work/examples"
    # The registry removes override_path from the examples, and the version is not there yet.
    for manifest in "$work"/examples/*/main/idf_component.yml; do
        sed "s#override_path:.*#override_path: $work/managed/andyshinn__flexifi#" "$manifest" > "$manifest.new"
        mv "$manifest.new" "$manifest"
    done
    examples=$work/examples
else
    examples=$(cd "$(dirname "$0")/../idf/examples" && pwd)
fi

build() {  # name, example, extra sdkconfig default
    local project=$examples/$2 dir=$work/build/$1 extra=${3:-}
    mkdir -p "$dir"
    printf '%s\n' "$extra" > "$dir.defaults"
    local defaults=$dir.defaults
    if [ -f "$project/sdkconfig.defaults" ]; then
        defaults="$project/sdkconfig.defaults;$defaults"
    fi
    echo "== $1 for $target"
    idf.py -C "$project" -B "$dir" -DIDF_TARGET="$target" -DSDKCONFIG="$dir/sdkconfig" \
        -DSDKCONFIG_DEFAULTS="$defaults" build
    if [ -n "$extra" ] && ! grep -qxF -e "$extra" -e "# ${extra%=n} is not set" "$dir/sdkconfig"; then
        echo "$1: the build did not use $extra" >&2
        exit 1
    fi
}

for project in "$examples"/*/; do
    name=$(basename "$project")
    build "$name" "$name"
done
if [ -z "$package" ]; then
    build basic-without-pages basic CONFIG_FLEXIFI_BUILTIN_PAGES=n
fi
