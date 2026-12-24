# Writing native x86-64 applications for EncoreOS

*Developer guide, kept up to date as the SDK is built (roadmap M11). It
will become part of EncoreOS's documentation. Status: preview
(2026-12-20), reviewed twice; everything marked "not yet" is planned,
with its milestone in `docs/PROJECT.md`. The samples are listed in
section 9.*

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
8. Pixels and fast graphics
9. Building, packaging and installing
10. Reference: what is available
11. Porting an existing Mac program
12. Troubleshooting

## 1. What you need

- A Linux PC (or EncoreOS's own Terminal) with CMake 3.13 or later,
  Clang for x86-64, and Python 3 with Pillow (for icons).
- The EncoreOS SDK: the `encoreos-sdk-VERSION.tar.gz` package (GitHub
  releases tagged `sdk-v...`, or the `encoreos-sdk` artifact of the
  `sdk` workflow), or `sdk/` in the EncoreOS repository. The package has
  the app host prebuilt; from the repository, build it with Retro68
  (`sdk/apphost`) or set `ENCORE_APPHOST` to a prebuilt one.
- Retro68's `Rez` for applications with resource files (`ENCORE_REZ`,
  and `ENCORE_RINCLUDES` for its includes).
- Or, instead of all of the above, the SDK's container image, which has
  everything, Rez included:

  ```sh
  docker run --rm -v $PWD:/src -w /src ghcr.io/techniix/encoreos-sdk \
      sh -c 'cmake -S . -B build -DCMAKE_TOOLCHAIN_FILE=$ENCORE_TOOLCHAIN && cmake --build build'
  ```

- EncoreOS to run the result (a PC, or `macrt` on a development machine).

In the commands below, `SDK` is the folder holding `cmake/`, `include/`
and `samples/`: `encoreos-sdk-VERSION/sdk` in the package, or `sdk` in
the repository.

### Where programs run

On EncoreOS your program runs in a sandbox, as an unprivileged user with
no special rights:

- **Libraries.** It runs in EncoreOS's Linux system (Debian 13: Mesa,
  Wayland, SDL, everything a Linux program expects) when the person has
  set that up (it is set up the first time they install a Linux app);
  otherwise on EncoreOS's own small system, which has the C library
  (glibc 2.40) and little else. So link what you need statically, or
  depend only on the C library; C++'s runtime is linked into the program
  by the SDK. Programs that draw with the GPU (section 8) need the Linux
  system. Build against a glibc no newer than 2.40: the SDK's container
  image (glibc 2.35) is a safe place to build releases.
- **Files.** `$HOME` is the application's own data folder, kept between
  runs and private to it; the rest of the system is read-only; `/tmp`
  is empty at each start. Mac disks are reached through the File Manager
  (section 7), not by path.
- **Large data.** The program itself can be 12 MB at most (it lies in the
  application's resource fork). `add_application(... DATA file)` puts a file
  of any size into the data fork, so that the application is still one file;
  `EncoreAppDataSize` and `EncoreReadAppData(offset, buffer, length)` read
  it, a piece at a time. Grace & Dread carries 38 MB of music and sound so.
- **The rest.** The network is open (Grace & Dread's network games use it);
  the GPU and sound devices are there; other programs' files and
  processes are not.

## 2. Your first application

```c
#include <Encore/Encore.h>

int main(void)
{
    Rect r;
    WindowPtr w;
    EventRecord ev;

    EncoreInitToolbox();                 /* InitGraf ... InitCursor */
    SetRect(&r, 60, 60, 360, 200);
    w = NewCWindow(NULL, &r, "\pHello", true, documentProc,
                   (WindowPtr)-1, true, 0);
    for (;;) {
        WaitNextEvent(everyEvent, &ev, 30, NULL);
        if (ev.what == updateEvt && EncoreEventWindow(&ev) == w) {
            BeginUpdate(w);              /* draw when Mac OS asks */
            SetPortWindowPort(w);
            MoveTo(20, 40);
            DrawString("\pHello from x86-64");
            EndUpdate(w);
        } else if (ev.what == mouseDown || EncoreQuitRequested()) {
            break;
        }
    }
    return 0;
}
```

```cmake
cmake_minimum_required(VERSION 3.13)
project(Hello C)
add_application(Hello hello.c CREATOR "HeLo" ICON icon.png)
```

```sh
cmake -B build -DCMAKE_TOOLCHAIN_FILE=SDK/cmake/encore.toolchain.cmake
cmake --build build        # -> build/Hello.bin (MacBinary)
```

The build is optimised (`RelWithDebInfo`) unless you choose
`-DCMAKE_BUILD_TYPE=Debug`. `add_application(Name ...)` makes two
targets: `Name.program`, the x86-64 program (give it your libraries and
options: `target_link_libraries(Name.program PRIVATE m)`), and `Name`,
the packed application. Packing needs Python 3.

Copy `Hello.bin` to the Mac (any way you copy files there; EncoreOS's PC
Disks or Network Shares are easiest) and open it. The Finder sees an
ordinary application, with its own icon.

`ICON` takes square PNG artwork (256 pixels or more). The SDK makes the
whole classic icon family from it (32-bit for Mac OS 8.5 and later, 8-bit
and 1-bit with masks, large and small) and the Finder's bundle
(`'BNDL'`, `'FREF'` and the signature resource), so the Finder shows it.
Draw something that reads at 16 and 32 pixels. `DOC_ICON` gives the types
in `OPENS` an icon of their own, for documents with your creator.

## 3. The Toolbox from native code

Every Toolbox call you make runs in Mac OS 9, for real. That has a few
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
  `LineTo`, `DrawString`) is batched and costs almost nothing on your
  side. Draw in bursts, compute natively. Measured costs are in section
  10.
- **Some calls never leave your program.** Pure arithmetic on
  rectangles and points (`SetRect`, `OffsetRect`, `InsetRect`,
  `SectRect`, `UnionRect`, `PtInRect`, `EqualRect`, `EmptyRect`, `SetPt`,
  `AddPt`, `SubPt`, `EqualPt`) is computed by the SDK itself, at the
  PC's speed.
- **Mac addresses are 32-bit.** Convert an event's `message` to a window
  with `EncoreEventWindow(&event)`, not a plain cast, or windows above
  2 GB in Mac memory will not compare equal.

## 4. Resources

Write resources in Rez (`.r` files) and list them in `add_application`
(`RESOURCES app.r`); Word Count keeps its texts (`'STR#'`) and its
version for Get Info (`'vers'`) that way;
they go into the application's resource fork and Mac OS uses them
directly: `GetNewCWindow(128, ...)`, `GetMenu(128)`, `GetNewDialog`,
`GetIndString`, icons and `'BNDL'` for the Finder, `'SIZE'` for memory.
Retro68's `Rez` understands the classic templates (`Types.r`, `Menus.r`,
`Dialogs.r`...) from Multiversal.

## 5. Events, time and threads

Your `main` is the application. Write the classic event loop with
`WaitNextEvent`; Mac OS schedules you exactly as it schedules a PowerPC
program.

Until your program changes the menu bar (`InsertMenu`, `SetMenuBar`,
`ClearMenuBar`, `DeleteMenu`), EncoreOS shows one for it: the Apple menu
with "About *Name*..." and the desk accessories, and File with Quit
(Command-Q ends the program). Those clicks and keys are handled before
your program sees the event, which arrives as a null event. Install your
own menus and the default ones go away.

Apple events are handled for you: when `WaitNextEvent` (or
`GetNextEvent`) returns a `kHighLevelEvent`, EncoreOS has already run it
through its handlers (open application, open documents, quit). Check
`EncoreQuitRequested()` then: it is true when the Finder (Shut Down,
Restart) or another program asked you to quit. The documents of an
open-documents event are taken with `EncoreNextDocument` (section 7);
`EncoreStartupKind()` says whether you were opened on your own (1) or
with documents (2). Unlike a PowerPC program, your code does not stop the Mac while
it computes: between Toolbox calls Mac OS keeps running other programs,
and you can create POSIX threads that run on all cores. Only one thread
may call the Toolbox at a time (the SDK enforces it).

### Callbacks

Toolbox calls that take a procedure pointer take an ordinary C function
of your program. Write it with the classic signature and pass it as you
would on a Mac; `NewXxxUPP` and `DisposeXxxUPP` exist so existing code
compiles, and do nothing:

```c
static Boolean filter(DialogPtr d, EventRecord *ev, short *item)
{
    if (ev->what == keyDown && (ev->message & charCodeMask) == '\r') {
        *item = ok;
        return true;
    }
    return false;
}
...
ModalDialog(NewModalFilterUPP(filter), &item);
```

When Mac OS calls the procedure, the app host sends your program a
CALLBACK frame; libencore runs your function on the thread that made
the Toolbox call that caused it (that thread is waiting for the call's
result) and sends back its result and anything it changed through its
pointer arguments. Your function may call the Toolbox, and callbacks may
nest: Color Mixer's dialog filter calls `TrackControl`, which calls the
scroll bar's action procedure, all in x86-64 code.

Available callback types: `ModalFilterUPP` (ModalDialog, Alert and its
variants), `ControlActionUPP` (TrackControl, SetControlAction),
`UserItemUPP` (a dialog's user items, set with `EncoreSetUserItem`, which
replaces the classic `SetDialogItem` with a procedure cast to `Handle`),
and `DeviceLoopDrawingUPP` (DeviceLoop). Others must be `NULL`; the SDK
stops with a message if one is not. `(ControlActionUPP)-1` keeps its
classic meaning (the control's own action).

Things to know:

- A callback costs a round trip, about as much as a call that answers.
- Calls that may run your callbacks (DrawDialog, UpdateDialog,
  DialogSelect, IsDialogEvent, DrawControls, Draw1Control,
  UpdateControls) are not batched, so your callbacks run in program
  order.
- An application can use 16 different functions of each callback type,
  and callbacks can nest four deep.
- A dialog that draws in colour needs a colour port: use
  `NewColorDialog`, not `NewDialog`, as on a real Mac.

## 6. Memory, handles and Mac objects

Your own memory is the PC's: `malloc`, as much as you need, 64-bit.
Mac memory (handles from `NewHandle`, resources, regions, pictures)
lives in your Mac partition (`'SIZE'`) and is used for what the Toolbox
needs to own. Copy data in and out with `EncoreGetHandleData` and
`EncoreSetHandleData` (any size; Set grows the handle when needed). The
bytes are the Mac's: big-endian, in 68K layouts, so read numbers in them
with `(p[0] << 8) | p[1]` and the like. A call that takes a raw `Ptr`
to Mac memory is offered only where the SDK can move the data for you
(`TESetText`, `TEInsert`, `PutScrap`, `DrawText`...); the others are
left out (section 10).

## 7. Files and documents

Use the File Manager as usual (`FSpOpenDF`, `GetEOF`, `FSRead`,
`FSWrite`, `FSClose`...). Files are on Mac OS's disks, so reading and
writing go through Mac OS; `FSRead` and `FSWrite` take buffers of any
size (the SDK splits them into 64 KB pieces), so read a file whole and
work on it in memory.

**Documents.** When the person opens documents with your application
(double-clicks one of its documents, or drops files on its icon),
`WaitNextEvent` returns a `kHighLevelEvent`; take the files then:

```c
case kHighLevelEvent:
    while (EncoreNextDocument(&spec, &print))
        open_document(&spec);           /* an FSSpec, as on a Mac */
    break;
```

`print` is true for a print-documents event. Declare the document types
your application opens with `OPENS` in `add_application` (four-character
types, `'****'` for any), so the Finder lets them be dropped on it:

```cmake
add_application(WordCount wordcount.c CREATOR "EnWc" ICON icon.png OPENS TEXT)
```

`sdk/samples/wordcount` is a complete example.

## 8. Pixels and fast graphics

`EncoreDrawPixels(window, left, top, width, height, pixels, rowPixels)`
puts 32-bit `0xAARRGGBB` pixels from your own memory into a window (alpha
is ignored), clipped to the window as usual. On a screen of thousands of
colours or fewer they are dithered to 16 bits before they travel; the data
travels in strips, so any size works. This is how
`fractals` shows its pictures. It costs about 35 ms for 640 x 360
today (section 10), dominated by Mac OS's copy in the emulated machine;
fine for pictures and modest animation.

**Native surfaces.** For animation, video and 3D, draw with the PC's GPU
into a *native surface*: a rectangle of your window that you render with
OpenGL ES, OpenGL or Vulkan (through EGL or Vulkan's WSI on Wayland), at
the screen's real resolution and the GPU's own speed. Its pixels never
pass through Mac OS: EncoreOS puts them on the screen where your window
shows the area, and everything Mac OS draws over it (other windows,
menus, alerts, drag outlines) covers it exactly.

```c
#include <Encore/Surface.h>

EncoreSurface *s = EncoreNewSurface(window, &area);   /* NULL: none here */
EncoreSurfaceGetSize(s, &w, &h);                       /* pixels */
struct wl_egl_window *ew = wl_egl_window_create(EncoreSurfaceWlSurface(s), w, h);
EGLDisplay dpy = eglGetPlatformDisplay(EGL_PLATFORM_WAYLAND_KHR, EncoreSurfaceDisplay(s), NULL);
...
/* each frame */
if (EncoreSurfacePoll(s)) { EncoreSurfaceGetSize(s, &w, &h); wl_egl_window_resize(ew, w, h, 0, 0); }
... draw ... eglSwapBuffers(dpy, es);
```

Three duties come with it:

- After `DragWindow`, after resizing the window, or to move the area,
  call `EncoreSurfaceUpdate(s, &newArea or NULL)`.
- In your update event, between `BeginUpdate` and `EndUpdate`, call
  `EncoreSurfaceDrawKey(s)`: it paints the area in the colour EncoreOS
  shows the surface through. Do not draw over the area with QuickDraw.
- `EncoreSurfacePoll(s)` once a frame.

The surface shows only: clicks and keys still arrive as Mac events for
your window. It needs a **millions-of-colours** (32-bit) screen, EncoreOS's default; on other depths `EncoreNewSurface` still
works but nothing shows, so offer `EncoreDrawPixels` as a fallback.
Build with `add_application(... SURFACE)` and link your GPU API
(`pkg_check_modules(... egl glesv2 wayland-egl)`). `sdk/samples/plasma`
is a complete example: an OpenGL ES 2 shader at about 100 frames a second
on the test machine's software renderer, with a QuickDraw status line
under it.

Not yet: an SDL3 backend built on native surfaces (M12).

## 9. Building, packaging and installing

`add_application(Name sources... [RESOURCES files.r] [CREATOR "xxxx"]
[TYPE "APPL"] [ICON icon.png] [DOC_ICON doc.png] [OPENS TYPE...])` builds the x86-64
program, compiles the resources, and packs both with the SDK's app host
into `Name.bin` (MacBinary). The app host is a small PowerPC program
that is the same for every native app; it carries your program inside
and starts it on the PC.

Programs link only the Toolbox calls they use (the SDK's library is
built with one section per function): Hello's program is 23 KB.

**C++.** Write C++ as usual; the Toolbox headers are C++-clean, and the
standard library, threads and exceptions work as on any Linux program.
List both languages in the project, because the SDK's own library is C:

```cmake
project(Life C CXX)
set(CMAKE_CXX_STANDARD 17)
add_application(Life life.cpp CREATOR "EnLf" ICON icon.png)
```

`sdk/samples/life` is a C++17 example (classes, `std::vector`,
`std::thread`, `<chrono>`).

**A whole application.** Grace & Dread, the god game bundled with EncoreOS
(`os/grace-dread.sh DIR` fetches its source), is the largest example: menus, a toolbar drawn in pixels,
Standard File, documents, a simulation on every core.

**Samples.** `hello` (the smallest), `fractals` (the bundled demo:
menus, all cores, pixels), `colormixer` (dialogs and callbacks),
`wordcount` (documents and files), `life` (C++), `plasma` (GPU
surface), `callbench` (costs).

## 10. Reference: what is available

The generated list of available calls is `sdk/toolbox/available.txt`
(825 Toolbox calls from 25 managers, Standard File included, and
EncoreOS's own). Calls not yet
available are left out of the headers, so a missing one is a compile
error, never a crash. Procedure pointers work for the callback types in
section 5; others must be `NULL` (the SDK stops with a message if one is
not).

EncoreOS's own calls, beside the Toolbox:

| Call | Does |
|---|---|
| `EncoreInitToolbox()` | Connects; replaces InitGraf ... InitCursor |
| `EncoreFlush()` | Sends queued drawing now |
| `EncoreEventWindow(&ev)` | The window of an update or activate event |
| `GetWindowPort`, `SetPortWindowPort`, `GetPortBounds`, `GetWindowPortBounds`, `GetWindowKind`, `GetDialogWindow` | Carbon's accessors |
| `EncoreGetScreenBounds(&r)` | The main screen's rectangle |
| `EncoreGetMouseInWindow(w, &pt)` | The mouse in a window's coordinates |
| `EncoreGetHandleData`, `EncoreSetHandleData` | Copy a handle's contents (64 KB per call) |
| `EncoreDrawPixels(...)` | 32-bit pixels into a window |
| `EncoreDrawPixels16(...)` | The same with 16-bit pixels (five bits each of red, green and blue) |
| `EncoreGetScreenDepth()` | Bits a pixel of the main screen: 32, 16, 8... |
| `EncoreAlert(type, text, explanation)` | A Mac OS alert without resources (0 stop, 1 note, 2 caution) |
| `EncoreAsk(question, explanation, yes, no, cancel)` | The same with buttons of your own, as in "Save changes?"; 1 yes, 2 cancel, 3 no; an empty string leaves a button out |
| `EncoreSetCursorID(id)` | A `'CURS'` cursor by ID (4 is the watch), 0 for the arrow |
| `EncoreQuitRequested()` | Mac OS has asked the application to quit |
| `EncoreMacMicroseconds()` | Mac OS's microsecond clock |
| `EncoreSetUserItem(dialog, item, proc)` | A dialog user item's drawing procedure (section 5) |
| `EncoreNextDocument(&spec, &print)` | The next document to open or print (section 7) |
| `EncoreStartupKind()` | Opened on its own (1), with documents (2), not known yet (0) |
| `EncoreSetArrowCursor()` | The arrow cursor (`InitCursor` does the same) |
| `EncoreCToPStr`, `EncorePToCStr`, `EncorePStrPrintf` | C and Pascal strings (`CopyCStringToPascal` and friends too) |
| `NumToString`, `StringToNum` | As the Toolbox's, computed in the program |

Measured costs (2026-12-20, macrt on a 2-core build machine, Mac OS 9.2.2,
`sdk/samples/callbench`):

| | Cost |
|---|---|
| A call that answers (`TickCount`) | 19 us |
| A call that answers nothing (`MoveTo`, `LineTo`), drawing included | 1.7 us |
| `EncoreDrawPixels` 640 x 360 | 35 ms |

Your own code runs at the PC's full speed meanwhile; these costs are only
paid at the Toolbox.

## 11. Porting an existing Mac program

Most classic C code needs these changes: replace direct field access on
Mac objects with accessors; replace `**handle` with
`EncoreGetHandleData`; keep everything else. The start-up sequence
(`InitGraf` ... `InitCursor`, `MaxApplZone`, `MoreMasters`),
`ExitToShell`, `HLock`/`HUnlock` and Mac OS 8.5's `EnableMenuItem`,
`DisableMenuItem` and `CheckMenuItem` compile as they are (`Encore.h`
defines them; `ENCORE_NO_CLASSIC_COMPAT` turns that off). `WindowPtr`,
`WindowRef`, `DialogPtr` and `GrafPtr` relate as in Apple's headers, so
`SetPort(window)` works, in C++ too.

Watch `long`: on a classic Mac it is 32 bits, here it is 64. Where the
Toolbox takes a pointer to a 32-bit value (`FSRead`'s count, `GetEOF`),
declare the variable `LONGINT`, `SInt32` or `Size`; the compiler warns
about a `long *`.

## 12. Troubleshooting

- **The application opens and closes at once.** Your program ended:
  look at its standard error: on EncoreOS it goes to the session's log
  (`journalctl -u encoreos-session` in EncoreOS's Terminal). A program
  that returns from `main` quits the application, like a classic one.
- **A call seems to do nothing.** Calls that answer nothing are sent in
  batches, so their errors are not reported. Debug mode answers every
  call and stops the program with the call's number when Mac OS cannot
  make it (`SDK/toolbox/numbers.txt` names the number): set
  `ENCORE_SYNC=1`, or create a file `.encore-sync` in the application's
  data folder (`/var/lib/encoreos/native-data/<Name>` on the PC). It is
  slow; take it out afterwards.
- **"This application runs only on EncoreOS".** The application file was
  opened on a Mac or in another emulator; its program is for the PC's
  processor.
- **Testing without Mac OS.** `SDK/tests/fakehost.py --max-calls 2000
  PROGRAM` answers every call with zeros and ends the program after that
  many calls (its event loop sees only null events, so it would not end
  on its own), then lists the calls made most, by name. Use it to test
  start-up on any Linux machine and in CI.
  With `--press-return`, a `ModalDialog` that passes a filter runs the
  filter once with a Return key-down event, as Mac OS would.
- **"...more different callbacks than EncoreOS supports".** Each callback
  type has 16 trampolines; pass the same function again rather than a new
  one for each dialog or control.
- **A callback that never comes, or a Mac that stops answering.**
  Callbacks run while your program waits for an answer from the Toolbox.
  A call that answers nothing but runs your callbacks (drawing a dialog
  with user items, say) is sent at once and waited for if the SDK knows
  it does (`callback_calls` in `SDK/toolbox/annotations.yaml`); if you
  find one it does not know, call `EncoreFlush()` after it and tell us.
- **Drawing from several threads.** One thread at a time talks to the
  Toolbox, and a call that waits (such as `WaitNextEvent`) holds the
  others back meanwhile. Let worker threads compute and the main thread
  draw, as `fractals` and `life` do.
