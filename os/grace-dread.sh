#!/bin/sh
# Fetch the source of the Grace & Dread that EncoreOS bundles.
#
#   os/grace-dread.sh DIR      afterwards DIR/src is the game's own folder
#
# os/grace-dread.pin says which version, and from where.
#
# SPDX-License-Identifier: GPL-2.0-or-later
set -eu
here=$(cd "$(dirname "$0")" && pwd)
dir=$1
pin() { sed -n "s/^$1=//p" "$here/grace-dread.pin"; }
rm -rf "$dir"
git init -q "$dir/git"
git -C "$dir/git" fetch -q --depth 1 --filter=blob:none "$(pin repository)" "$(pin commit)"
test "$(git -C "$dir/git" rev-parse FETCH_HEAD)" = "$(pin commit)"
git -C "$dir/git" remote add origin "$(pin repository)"
git -C "$dir/git" config remote.origin.promisor true
git -C "$dir/git" config remote.origin.partialclonefilter blob:none
git -C "$dir/git" sparse-checkout set "$(pin path)"
git -C "$dir/git" checkout -q FETCH_HEAD
mv "$dir/git/$(pin path)" "$dir/src"
rm -rf "$dir/git"
test -s "$dir/src/CMakeLists.txt"
