#!/bin/sh
# Build macrt: pinned upstream QEMU + the EncoreOS patch series.
#
#   macrt/build.sh [QEMU_SRC] [BUILD_DIR]
#
# QEMU_SRC defaults to build/macrt/qemu. If it doesn't exist it is cloned
# at the pinned tag. The tree must be at the pinned commit with no local
# changes; the series in macrt/patches is then applied with `git apply`.
# Output: BUILD_DIR/qemu-system-ppc (default build/macrt/out), with the
# EncoreOS firmware in its data directory when a PowerPC cross compiler
# (gcc-powerpc-linux-gnu) is installed.
#
# Environment: MACRT_TARGETS (default ppc-softmmu), MACRT_CONFIGURE_ARGS
# (extra configure flags), MACRT_JOBS (ninja -j).
set -eu

here=$(cd "$(dirname "$0")" && pwd)
repo=$(dirname "$here")
src=${1:-$repo/build/macrt/qemu}
out=${2:-$repo/build/macrt/out}
targets=${MACRT_TARGETS:-ppc-softmmu}

pin() { sed -n "s/^$1=//p" "$here/qemu.pin"; }
tag=$(pin tag); commit=$(pin commit); url=$(pin url)

if [ ! -e "$src/.git" ]; then
    echo "macrt: cloning QEMU $tag into $src"
    git clone --quiet --depth 1 --branch "$tag" "$url" "$src"
fi

head=$(git -C "$src" rev-parse HEAD)
if [ "$head" != "$commit" ]; then
    echo "macrt: $src is at $head, expected $commit ($tag)" >&2
    exit 1
fi
if [ -n "$(git -C "$src" status --porcelain --untracked-files=no)" ]; then
    echo "macrt: $src has local changes; use a clean checkout" >&2
    exit 1
fi

while read -r p; do
    case "$p" in ''|'#'*) continue ;; esac
    echo "macrt: applying $p"
    git -C "$src" apply --whitespace=nowarn "$here/patches/$p"
done < "$here/patches/series"

mkdir -p "$out"
cd "$out"
# shellcheck disable=SC2086
"$src/configure" --target-list="$targets" --enable-plugins --enable-virtfs \
    --disable-docs --disable-werror ${MACRT_CONFIGURE_ARGS:-}
ninja ${MACRT_JOBS:+-j "$MACRT_JOBS"}

# EncoreOS firmware (guest/firmware): the paravirt machine uses it instead
# of OpenBIOS when it boots a Mac OS ROM file and finds encoreos-fw.elf
# among its firmware files. Put it next to openbios-ppc in the build's
# data directory (needs a PowerPC cross compiler; skipped without one).
if command -v "${CC:-powerpc-linux-gnu-gcc}" >/dev/null 2>&1; then
    "$repo/guest/firmware/build.sh" "$out/encoreos-fw" >/dev/null
    datadir=$(dirname "$(find "$out/qemu-bundle" -name openbios-ppc | head -n 1)")
    cp "$out/encoreos-fw/encoreos-fw.elf" "$datadir/"
    echo "macrt: EncoreOS firmware in $datadir"
else
    echo "macrt: no PowerPC cross compiler; paravirt keeps OpenBIOS" >&2
fi
echo "macrt: built $out/qemu-system-ppc"
