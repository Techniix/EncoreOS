#!/bin/sh
# Build classicvirtio's PowerPC NDRVs against Retro68's Multiversal
# interfaces plus EncoreOS's clean-room compatibility header.
#   guest/classicvirtio/build.sh SRC_DIR
set -eu
here=$(cd "$(dirname "$0")" && pwd)
src=$1
cd "$src"
make -k ndrv CDEFS="-DTYPE_BOOL -Dbool=_Bool -Dtrue=1 -Dfalse=0 -Wno-scalar-storage-order -Wall -include $here/compat.h" 2>&1 | tee build.log
