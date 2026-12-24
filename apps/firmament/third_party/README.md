# Third-party code in Firmament

| File | Project | Version | Licence |
|---|---|---|---|
| `stb_image.h` | [stb](https://github.com/nothings/stb) by Sean Barrett | v2.34 (commit 21866938) | MIT or public domain (the file's end), unchanged |
| `stb_vorbis.c` | [stb](https://github.com/nothings/stb) by Sean Barrett | v1.25 | MIT or public domain (the file's end), unchanged |

Firmament uses `stb_image.h` to decode the PNG sprite sheets built into
the program (`sheets.c`); only its PNG reader is compiled in.
`stb_vorbis.c` unpacks the music and the sounds (`music.c`, `bank.c`).
