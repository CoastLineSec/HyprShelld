#!/usr/bin/env bash
set -euo pipefail

if [[ $# -ne 2 ]]; then
    echo "Usage: bash build-and-test.sh EDS_SOURCE_ARCHIVE NEW_OUTPUT_DIRECTORY" >&2
    exit 2
fi

eds_recipe_dir=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)
eds_archive=$(realpath -e -- "$1")
eds_output=$(realpath -m -- "$2")
if [[ -e "$eds_output" || -L "$eds_output" ]]; then
    echo "The output directory must not already exist." >&2
    exit 2
fi
read -r eds_digest _ < <(sha256sum -- "$eds_archive")
if [[ "$eds_digest" != 2084dbdac396371b365d504c1ff45866ba8dca2f1252e5da1d3d9c33abdc1286 ]]; then
    echo "The archive does not match the pinned EDS 3.60.2 source." >&2
    exit 1
fi

mkdir -m 700 -- "$eds_output"
tar -xJf "$eds_archive" -C "$eds_output"
eds_source="$eds_output/evolution-data-server-3.60.2"
cmp -- "$eds_recipe_dir/EDS-COPYING" "$eds_source/COPYING"
patch --batch --forward --fuzz=0 -d "$eds_source" -p1 < "$eds_recipe_dir/calendar-origin.patch"

cmake -S "$eds_source" -B "$eds_output/build" -G Ninja \
    -DCMAKE_BUILD_TYPE=Debug -DCMAKE_INSTALL_PREFIX="$eds_output/not-installed" \
    -DENABLE_GTK=OFF -DENABLE_GTK4=OFF -DENABLE_GOA=OFF \
    -DENABLE_WEATHER=OFF -DENABLE_CANBERRA=OFF -DENABLE_EXAMPLES=OFF \
    -DENABLE_INTROSPECTION=OFF -DENABLE_VALA_BINDINGS=OFF \
    -DENABLE_GTK_DOC=OFF -DENABLE_INSTALLED_TESTS=OFF \
    -DWITH_LIBDB=OFF -DWITH_KRB5=OFF \
    -DENABLE_OAUTH2_WEBKITGTK=OFF -DENABLE_OAUTH2_WEBKITGTK4=OFF
cmake --build "$eds_output/build" --target edataserver ebackend edata-cal \
    ecalbackendcaldav ecalbackendfile evolution-calendar-factory evolution-source-registry \
    module-cache-reaper --parallel 4

# pkg-config supplies trusted compiler arguments for the installed EDS headers.
read -r -a eds_probe_flags <<< "$(pkg-config --cflags --libs libedataserver-1.2)"
c++ -std=c++23 -Wall -Wextra -Werror "$eds_recipe_dir/tests/transport-probe.cpp" \
    -o "$eds_output/transport-probe" "${eds_probe_flags[@]}"
python3 "$eds_recipe_dir/tests/run.py" --probe "$eds_output/transport-probe" \
    --library-path "$eds_output/build/src/libedataserver:$eds_output/build/src/camel" \
    --output "$eds_output/results.json" --lifecycle

read -r -a eds_calendar_flags <<< "$(pkg-config --cflags --libs libecal-2.0 libedataserver-1.2)"
c++ -std=c++23 -Wall -Wextra -Werror "$eds_recipe_dir/tests/pause-probe.cpp" \
    -o "$eds_output/pause-probe" "${eds_calendar_flags[@]}"
python3 -B "$eds_recipe_dir/tests/pause-test.py" --build "$eds_output/build" \
    --probe "$eds_output/pause-probe" --output "$eds_output" --label recipe \
    --registry-modules "$eds_output/build/src/modules/cache-reaper"
python3 -B "$eds_recipe_dir/tests/pause-admission-test.py" --build "$eds_output/build" \
    --probe "$eds_output/pause-probe" --output "$eds_output" --label recipe
