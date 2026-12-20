# Writing native x86-64 applications for EncoreOS

*Developer guide, kept up to date as the SDK is built (roadmap M11). It
will become part of EncoreOS's documentation. Status: first preview;
everything marked "not yet" is planned, with its milestone in
`docs/PROJECT.md`.*

EncoreOS runs Mac OS 9 on PCs. A **native application** is a Mac
application whose own code is x86-64: it runs on the PC's processor at
full speed, with all its cores and memory and its graphics card, while its
windows, menus and dialogs are real Mac OS 9 ones. People use it like any
other Mac program; you write it like a classic Mac program, with the
Toolbox calls you already know, in C or C++, built on Linux.

How it works underneath is in
[design/native-apps.md](design/native-apps.md). You do not need it to
write an app, but it explains the costs mentioned below.

## Contents

1. What you need
2. Your first application
3. The Toolbox from native code
4. Resources
5. Events, time and threads
6. Memory, handles and Mac objects
7. Files and documents
8. Fast graphics (not yet)
9. Building, packaging and installing
10. Reference: what is available
11. Porting an existing Mac program
12. Troubleshooting

## 1. What you need

- A Linux PC (or EncoreOS's own Terminal) with CMake 3.13 or later and a
  C compiler for x86-64 (GCC or Clang).
- The EncoreOS SDK (`sdk/` in the EncoreOS repository).
- Retro68's `Rez` for resources. The SDK's Docker image has everything.
- EncoreOS to run the result (a PC, or `macrt` on a development machine).

## 2. Your first application

```c
#include <Encore/Toolbox.h>

int main(void)
{
    Rect r;
    WindowPtr w;
    EventRecord ev;

    EncoreInitToolbox();                 /* InitGraf ... InitCursor */
    SetRect(&r, 60, 60, 360, 200);
    w = NewCWindow(NULL, &r, "\pHello", true, documentProc,
                   (WindowPtr)-1, true, 0);
    SetPortWindowPort(w);
    MoveTo(20, 40);
    DrawString("\pHello from x86-64");
    while (!Button())
        WaitNextEvent(everyEvent, &ev, 30, NULL);
    return 0;
}
```

```cmake
cmake_minimum_required(VERSION 3.13)
project(Hello C)
add_application(Hello hello.c CREATOR "HeLo")
```

```sh
cmake -B build -DCMAKE_TOOLCHAIN_FILE=$ENCORE_SDK/cmake/encore.toolchain.cmake
cmake --build build        # -> build/Hello.bin (MacBinary)
```

Copy `Hello.bin` to the Mac (any way you copy files there; EncoreOS's PC
Disks or Network Shares are easiest) and open it. The Finder sees an
ordinary application.

## 3. The Toolbox from native code

Every Toolbox call you make runs in Mac OS 9, for real. That has three
consequences worth knowing from the start:

- **Names and types are the classic ones.** `Rect`, `Point`, `Str255`,
  `OSErr`, `WindowPtr`... Structures you own (`Rect`, `Point`,
  `EventRecord`) are ordinary structures in your memory, in the PC's
  byte order; the SDK converts them on the way.
- **Mac objects are opaque.** A `WindowPtr`, `Handle` or `ControlHandle`
  refers to something in Mac memory; you can pass it around and back to
  the Toolbox, but not look inside. Use the accessor functions, in the
  style Carbon introduced: `GetWindowPortBounds`, `GetPortBounds`,
  `GetControlValue`, `GetHandleSize`, `EncoreGetHandleData`.
- **A call is not free.** A call that answers something (`GetMouse`,
  `NewHandle`) waits for Mac OS; a call that answers nothing (`MoveTo`,
  `LineTo`, `DrawString`) is batched and costs almost nothing. Draw in
  bursts, compute natively. Measured costs are in section 10.

## 4. Resources

Write resources in Rez (`.r` files) and list them in `add_application`;
they go into the application's resource fork and Mac OS uses them
directly: `GetNewCWindow(128, ...)`, `GetMenu(128)`, `GetNewDialog`,
`GetIndString`, icons and `'BNDL'` for the Finder, `'SIZE'` for memory.
Retro68's `Rez` understands the classic templates (`Types.r`, `Menus.r`,
`Dialogs.r`...) from Multiversal.

## 5. Events, time and threads

Your `main` is the application. Write the classic event loop with
`WaitNextEvent`; Mac OS schedules you exactly as it schedules a PowerPC
program. Unlike a PowerPC program, your code does not stop the Mac while
it computes: between Toolbox calls Mac OS keeps running other programs,
and you can create POSIX threads that run on all cores. Only one thread
may call the Toolbox at a time (the SDK enforces it).

## 6. Memory, handles and Mac objects

Your own memory is the PC's: `malloc`, as much as you need, 64-bit.
Mac memory (handles, pointers from `NewPtr`) lives in your Mac
partition (`'SIZE'`) and is used for what the Toolbox needs to own
(resources, regions, pictures). Copy data in and out with
`EncoreGetHandleData` and `EncoreSetHandleData`.

## 7. Files and documents

Use the File Manager as usual (`FSpOpenDF`, `FSRead`...), or Navigation
Services for Open and Save dialogs. Not yet: Apple events (open
documents, quit), arriving through `AEInstallEventHandler`.

## 8. Fast graphics (not yet)

Planned: a native surface over a window's content that you draw with
Vulkan or OpenGL at the GPU's speed, and an SDL3 backend.

## 9. Building, packaging and installing

`add_application(Name sources... [RESOURCES files.r] [CREATOR "xxxx"]
[TYPE "APPL"])` builds the x86-64 program, compiles the resources, and
packs both with the SDK's app host into `Name.bin` (MacBinary). The app
host is a small PowerPC program that is the same for every native app;
it carries your program inside and starts it on the PC.

## 10. Reference: what is available

The generated list of available calls is `sdk/toolbox/available.txt`.
Calls not yet available are left out of the headers, so a missing one is
a compile error, never a crash.

## 11. Porting an existing Mac program

Most classic C code needs these changes: replace direct field access on
Mac objects with accessors; replace `**handle` with
`EncoreGetHandleData`; keep everything else.

## 12. Troubleshooting

Not yet written.
