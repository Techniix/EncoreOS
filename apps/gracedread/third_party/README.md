# Third-party code in Grace & Dread

| File | Project | Version | Licence |
|---|---|---|---|
| `stb_image.h` | [stb](https://github.com/nothings/stb) by Sean Barrett | v2.34 (commit 21866938) | MIT or public domain (the file's end), unchanged |
| `stb_image_write.h` | [stb](https://github.com/nothings/stb) by Sean Barrett | v1.19 | MIT or public domain (the file's end), unchanged |
| `stb_vorbis.c` | [stb](https://github.com/nothings/stb) by Sean Barrett | v1.25 | MIT or public domain (the file's end), unchanged |

Grace & Dread uses `stb_image.h` to decode the PNG sprite sheets built into
the program (`sheets.c`); only its PNG reader is compiled in.
`stb_image_write.h` and `stb_image.h` also pack and unpack a world for the
network (`squeeze.c`): both hold a small zlib.
`stb_vorbis.c` unpacks the music and the sounds (`music.c`, `bank.c`).

Not in this directory: [Mbed TLS](https://github.com/Mbed-TLS/mbedtls) 3.6.8
(Apache-2.0 or GPL-2.0-or-later; used under Apache-2.0), the TLS of the way to
the game rooms (`rooms.c`). CMake fetches its release and checks the hash.
