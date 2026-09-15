#!/usr/bin/env bash
set -euo pipefail

if [[ ( $# -ne 3 && $# -ne 4 ) || ( $1 != hyprlock && $1 != hyprlogin ) ]]; then
    echo 'Usage: build-native.sh hyprlock|hyprlogin UPSTREAM_ARCHIVE NEW_BUILD_DIRECTORY [ABSOLUTE_HELPER_PATH]' >&2
    exit 2
fi
native_kind=$1
native_helper=${4:-/usr/libexec/hyprshelld/hyprshelld-lock-control}
if [[ $native_helper != /* || $native_helper == *$'\n'* || $native_helper == *$'\r'* || $native_helper == *';'* || $native_helper == *'"'* ]]; then
    echo 'The helper path must be an absolute path without configuration delimiters.' >&2
    exit 2
fi
native_archive=$(realpath -- "$2")
native_output=$(realpath -m -- "$3")
native_package=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)
native_product=$(realpath -- "$native_package/../..")
if [[ -e $native_output ]]; then
    echo 'The build directory must not exist; use a new disposable directory.' >&2
    exit 2
fi
case $native_kind in
    hyprlock)
        native_sha=7f653b87765bcfff7c1f8e04af326a7e73bbcacd1fb7d4436f6a16624a2247bb
        native_pin=v0.9.6
        native_prefix=HYPRLOCK
        ;;
    hyprlogin)
        native_sha=47a865ea4c3980505bde4ac52e441ed534198ee56ce17b386c4c773b9b9b2cdc
        native_pin=13d62762dc3be409e935fcb038ba9135b4a2daba
        native_prefix=HYPRLOGIN
        ;;
esac
native_actual=$(sha256sum -- "$native_archive")
if [[ ${native_actual%% *} != "$native_sha" ]]; then
    echo 'Upstream source archive checksum mismatch.' >&2
    exit 1
fi
mkdir -p -- "$native_output/source"
tar --extract --gzip --file "$native_archive" --strip-components=1 --directory "$native_output/source" --no-same-owner
if [[ $native_kind == hyprlock ]] && ! cmp --silent -- "$native_output/source/LICENSE" "$native_package/hyprlock.LICENSE"; then
    echo 'The bundled Hyprlock license does not match the pinned source archive.' >&2
    exit 1
fi
patch --directory "$native_output/source" --strip=1 --forward --batch --input "$native_package/$native_kind-controls-v1.patch"
native_login_args=()
if [[ $native_kind == hyprlogin ]]; then
    if ! cmp --silent -- "$native_output/source/LICENSE" "$native_package/hyprlogin.LICENSE"; then
        echo 'The bundled Hyprlogin license does not match the pinned source archive.' >&2
        exit 1
    fi
    patch --directory "$native_output/source" --strip=1 --forward --batch --input "$native_package/hyprlogin-companion-v1.patch"
    native_login_args+=("-DHSD_STARTUP_STATUS_SOURCE_DIR=$native_product/src/login")
fi
cmake -S "$native_output/source" -B "$native_output/build" -G Ninja \
    -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX=/usr -DBUILD_TESTING=ON \
    "-D${native_prefix}_COMMIT=$native_pin" "-D${native_prefix}_VERSION_COMMIT=$native_pin" \
    "-DHSD_CONTROL_SOURCE=$native_product/src/lock_login/native" \
    "-DHSD_CONTROL_HELPER=$native_helper" "${native_login_args[@]}"
cmake --build "$native_output/build" --parallel "${CMAKE_BUILD_PARALLEL_LEVEL:-2}"
ctest --test-dir "$native_output/build" --output-on-failure
"$native_output/build/hyprshelld-$native_kind" --hsd-controls-version
if [[ $native_kind == hyprlogin ]]; then
    "$native_output/build/hyprshelld-hyprlogin" --hsd-login-version
fi
printf 'Built %s\nNo files installed; no desktop or login service changed.\n' "$native_output/build/hyprshelld-$native_kind"
