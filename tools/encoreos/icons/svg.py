# SPDX-License-Identifier: GPL-2.0-or-later
"""SVG icons as pictures, through librsvg and cairo.

Called with ctypes: EncoreOS's image has the libraries but neither
rsvg-convert nor a Python binding (Buildroot builds librsvg without its
tools). Most Flathub apps ship their icon only as SVG.
"""
from __future__ import annotations

import ctypes as C
import ctypes.util
import io
from pathlib import Path

_FORMAT_ARGB32 = 0


class _Rect(C.Structure):
    _fields_ = [("x", C.c_double), ("y", C.c_double), ("width", C.c_double), ("height", C.c_double)]


def _load(name: str, soname: str) -> C.CDLL:
    try:
        return C.CDLL(soname)
    except OSError:
        found = ctypes.util.find_library(name)
        if not found:
            raise RuntimeError(f"SVG icons need {soname}") from None
        return C.CDLL(found)


def _call(lib: C.CDLL, name: str, result, *types):
    f = getattr(lib, name)
    f.restype, f.argtypes = result, types
    return f


def svg_to_png(path: Path, size: int = 256) -> bytes:
    """The drawing as a PNG, scaled to fit size x size, centred."""
    rsvg, cairo = _load("rsvg-2", "librsvg-2.so.2"), _load("cairo", "libcairo.so.2")
    gobject = _load("gobject-2.0", "libgobject-2.0.so.0")
    p = C.c_void_p
    handle = _call(rsvg, "rsvg_handle_new_from_file", p, C.c_char_p, p)(str(path).encode(), None)
    if not handle:
        raise RuntimeError(f"{path} is not an SVG drawing")
    surface = _call(cairo, "cairo_image_surface_create", p, C.c_int, C.c_int, C.c_int)(_FORMAT_ARGB32, size, size)
    context = _call(cairo, "cairo_create", p, p)(surface)
    out = io.BytesIO()
    writer = C.CFUNCTYPE(C.c_int, p, C.POINTER(C.c_ubyte), C.c_uint)

    @writer
    def write(_closure, data, length):
        out.write(C.string_at(data, length))
        return 0

    try:
        room = _Rect(0, 0, size, size)
        if not _call(rsvg, "rsvg_handle_render_document", C.c_int, p, p, C.POINTER(_Rect), p)(
                handle, context, C.byref(room), None):
            raise RuntimeError(f"{path} could not be drawn")
        _call(cairo, "cairo_surface_flush", None, p)(surface)
        if _call(cairo, "cairo_surface_write_to_png_stream", C.c_int, p, writer, p)(surface, write, None) != 0:
            raise RuntimeError(f"{path} could not be drawn")
    finally:
        _call(cairo, "cairo_destroy", None, p)(context)
        _call(cairo, "cairo_surface_destroy", None, p)(surface)
        _call(gobject, "g_object_unref", None, p)(handle)
    return out.getvalue()
