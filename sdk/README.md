# EncoreOS native SDK

Native applications for EncoreOS: x86-64 programs, written in C or C++,
that are ordinary Mac OS 9 applications to the person using them. Their
windows, menus, dialogs and files are Mac OS 9's own; their code runs at
the PC's full speed, on every core, with all its memory.

The developer guide is `docs/native-sdk.md` (in the repository,
`docs/native-sdk.md`); the design is `docs/native-apps-design.md` in this
package (`docs/design/native-apps.md` in the repository).

## Quick start

You need Clang, CMake 3.13 or later, and Python 3 with Pillow (for
icons) and PyYAML (only to regenerate the Toolbox). Retro68's `Rez` is
needed only by applications with resource files.

```sh
cmake -S sdk/samples/hello -B build/hello \
      -DCMAKE_TOOLCHAIN_FILE=$PWD/sdk/cmake/encore.toolchain.cmake
cmake --build build/hello
```

`build/hello/Hello.bin` is the application (MacBinary). Copy it to
EncoreOS's Mac side (a shared folder, or a disk) and open it.

Test a program on any Linux machine without Mac OS:

```sh
python3 sdk/tests/fakehost.py --max-calls 2000 build/hello/Hello.program
```

## Docker

The SDK's image has everything, Rez included:

```sh
docker run --rm -v $PWD:/src -w /src ghcr.io/techniix/encoreos-sdk \
    sh -c 'cmake -S . -B build -DCMAKE_TOOLCHAIN_FILE=$ENCORE_TOOLCHAIN && cmake --build build'
```

## Samples

| Sample | Shows |
|---|---|
| `hello` | The smallest application |
| `fractals` | The demo bundled with EncoreOS: menus, all cores, pixels |
| `colormixer` | Dialogs and callbacks |
| `wordcount` | Opening documents, reading files |
| `life` | C++17 with the standard library and threads |
| `plasma` | Drawing with the GPU in a Mac window (needs EncoreOS's Linux system) |
| `callbench` | The cost of Toolbox calls |

## Licences

The SDK's headers, library, samples and CMake files are MIT-licensed:
applications built with it can use any licence. The build tools in
`tools/encoreos` (the packer, icon converter and Toolbox generator) are
GPL-2.0-or-later; they run at build time and put none of their own code
into applications. It includes Multiversal Interfaces (MIT,
`sdk/third_party/multiversal`). The prebuilt app host is built with
Retro68, whose runtime library (libretro) is GPL-3.0-or-later with the
GCC runtime library exception, so it places no conditions on your
application. No Apple code or resources are included.
