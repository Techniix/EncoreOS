#!/bin/sh
# SPDX-License-Identifier: MIT
# Packs the native SDK into encoreos-sdk-VERSION.tar.gz (docs/native-sdk.md,
# section 1): the headers, the library's sources, the CMake toolchain, the
# generated Toolbox, the samples, the packer and icon tools, the stand-in
# app host for tests, the guide, and the app host prebuilt.
#
#   sdk/package.sh VERSION APPHOST.bin [OUTDIR]
set -eu
version=$1
apphost=$2
outdir=${3:-.}
root=$(cd "$(dirname "$0")/.." && pwd)
stage=$(mktemp -d)
top="$stage/encoreos-sdk-$version"
mkdir -p "$top/sdk/prebuilt" "$top/tools" "$top/docs"
for d in cmake include libencore generated samples tests toolbox third_party; do
    cp -R "$root/sdk/$d" "$top/sdk/$d"
done
cp "$apphost" "$top/sdk/prebuilt/EncoreAppHost.bin"
cp -R "$root/tools/encoreos" "$top/tools/encoreos"
find "$top" -name __pycache__ -type d -prune -exec rm -rf {} +
cp "$root/docs/native-sdk.md" "$top/docs/"
cp "$root/docs/design/native-apps.md" "$top/docs/native-apps-design.md"
cp "$root/sdk/README.md" "$top/README.md"
echo "$version" > "$top/VERSION"
mkdir -p "$outdir"
tar -C "$stage" -czf "$outdir/encoreos-sdk-$version.tar.gz" "encoreos-sdk-$version"
rm -rf "$stage"
echo "$outdir/encoreos-sdk-$version.tar.gz"
