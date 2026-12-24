#!/bin/sh
# The licences of what the desktop versions are made with, for the package.
#   licences.sh BUILD-DIRECTORY
# SPDX-License-Identifier: MIT
here=$(cd "$(dirname "$0")/.." && pwd)
part() { printf '\n%s\n%s\n\n' "$1" "============================================================================"; }
echo "Grace & Dread uses the work of others. Our thanks to them."
part "Grace & Dread (the code; MIT licence)"
cat <<'M'
Copyright (c) 2026 Techniix

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.

The music is not under this licence: Copyright (c) 2026 Techniix, made with
Suno, all rights reserved.
M
part "Sounds"
cat "$here/sounds/README.md"
part "SDL (zlib licence)"
cat "${FW_SDL3:-$1/_deps/sdl3-src}/LICENSE.txt"
part "Mbed TLS (Apache License 2.0)"
sed -n '/Apache License/,/END OF TERMS/p' "${FW_MBEDTLS:-$1/_deps/mbedtls-src}/LICENSE"
part "stb_image, stb_image_write, stb_vorbis by Sean Barrett (MIT licence or public domain)"
sed -n '/^ALTERNATIVE A - MIT License/,/^SOFTWARE/p' "$here/third_party/stb_image.h"
part "The letters of the title"
echo "Drawn after Cinzel Decorative by Natanael Gama (SIL Open Font License 1.1)."
