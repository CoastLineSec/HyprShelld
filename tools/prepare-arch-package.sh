#!/usr/bin/env bash
# Stage this working tree (including uncommitted product files), never HEAD.
# The output is a local build input; this script does not install anything.
set -euo pipefail

if [[ $# != 1 ]]; then
    printf 'Usage: bash tools/prepare-arch-package.sh EMPTY_OUTPUT_DIRECTORY\n' >&2
    exit 2
fi

source_root=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd -P)
mkdir -p -- "$1"
package_stage=$(cd -- "$1" && pwd -P)
if [[ -n $(ls -A -- "$package_stage") ]]; then
    printf 'Package output directory must be empty: %s\n' "$package_stage" >&2
    exit 2
fi
case "$package_stage/" in
    "$source_root/"*)
        printf 'Package output directory must be outside the source tree.\n' >&2
        exit 2
        ;;
esac

# Explicit product roots exclude build output, Git state, private audits and
# machine configuration. Stable archive metadata gives identical content a
# stable snapshot version. Stop source edits while taking the snapshot.
tar --sort=name --mtime=@0 --owner=0 --group=0 --numeric-owner \
    --exclude='__pycache__' --exclude='*.pyc' --exclude='.qmlls.ini' \
    --transform='s,^,hyprshelld-source/,' \
    -czf "$package_stage/hyprshelld-source.tar.gz" \
    -C "$source_root" \
    CMakeLists.txt CMakePresets.json README.md data docs examples interfaces src tests tools packaging third_party

snapshot_sha=$(sha256sum -- "$package_stage/hyprshelld-source.tar.gz")
snapshot_sha=${snapshot_sha%% *}
sed -e "s/@SNAPSHOT@/${snapshot_sha:0:16}/g" \
    -e "s/@SHA256@/$snapshot_sha/g" \
    "$source_root/packaging/arch/PKGBUILD.in" > "$package_stage/PKGBUILD"
printf 'Staged local development snapshot in %s\n' "$package_stage"
printf 'Review PKGBUILD, then run makepkg in that directory. Nothing was installed.\n'
