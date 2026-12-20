#!/bin/sh
# Build the EncoreOS native modules (shared libraries macrt loads for
# the hypercall, target/ppc/encore_hcall.c in macrt).
#   host/native/build.sh OUT_DIR
set -eu
here=$(cd "$(dirname "$0")" && pwd)
mkdir -p "$1"
${CC:-cc} -O2 -Wall -Wextra -Werror -fPIC -shared -o "$1/demo.so" "$here/demo.c"
${CC:-cc} -O2 -Wall -Wextra -Werror -fPIC -shared -o "$1/app.so" "$here/app.c"
