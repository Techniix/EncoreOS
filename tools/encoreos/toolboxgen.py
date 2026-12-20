# SPDX-License-Identifier: GPL-2.0-or-later
"""Generate EncoreOS's remote Toolbox from Multiversal Interfaces.

Native x86-64 applications call the Mac OS 9 Toolbox by its classic names;
each call is marshalled into a frame, sent to the app host (a PowerPC
program in Mac OS) and made there for real (docs/design/native-apps.md).
This generator reads Multiversal Interfaces' YAML definitions (MIT, the
definitions Retro68's headers come from) and the SDK's annotations, and
writes:

  Toolbox.h          native header: types (host layout), constants, opaque
                     Mac objects, prototypes of the calls that can be made
  toolbox_calls.c    native side: one marshalling function per call
  dispatch.c         PowerPC side (app host): unpack, call, pack the result
  available.txt      the calls, one per line, for the guide

A call is included only when every argument and its result can be moved
safely: scalars, Mac objects (opaque 32-bit Mac addresses), structures by
value or by pointer with a known Mac layout, Pascal strings, and buffers
whose length an annotation names. Anything else is left out, so a missing
call is a compile error in the native program, never a crash.

Function numbers are stable: they are kept in numbers.txt and new calls
get new numbers.

Usage: python -m encoreos.toolboxgen DEFS_DIR SDK_TOOLBOX_DIR OUT_DIR
"""

import argparse
import glob
import os
import re
import sys

import yaml

ABI = 1

INT_TYPES = {
    "int8_t": (1, True), "uint8_t": (1, False), "char": (1, True),
    "signed char": (1, True), "unsigned char": (1, False), "bool": (1, False),
    "int16_t": (2, True), "uint16_t": (2, False), "short": (2, True),
    "unsigned short": (2, False),
    "int32_t": (4, True), "uint32_t": (4, False), "int": (4, True),
    "unsigned int": (4, False), "long": (4, True), "unsigned long": (4, False),
}


def load_defs(defs_dir):
    """All entries, with Executor-only ones dropped."""
    entries = []
    for path in sorted(glob.glob(os.path.join(defs_dir, "*.yaml"))):
        manager = os.path.splitext(os.path.basename(path))[0]
        for e in yaml.safe_load(open(path)) or []:
            only = str(e.get("only-for", "")).lower()
            if only and only != "retro68":
                continue
            e = dict(e)
            e["_manager"] = manager
            entries.append(e)
    return entries


class Model:
    """Types and functions from the definitions, with the classification
    rules of the remote Toolbox."""

    def __init__(self, entries, notes):
        self.typedefs = {}
        self.structs = {}
        self.funptrs = set()
        self.funptr_defs = {}
        self.enums = []
        self.functions = []
        self.notes = notes
        self.opaque = set(notes.get("opaque", []))
        for e in entries:
            if "typedef" in e:
                self.typedefs[e["typedef"]["name"]] = e["typedef"]["type"].strip()
            elif "struct" in e:
                s = e["struct"]
                if s.get("members") is not None:
                    self.structs[s["name"]] = s
            elif "funptr" in e:
                self.funptrs.add(e["funptr"]["name"])
                self.funptr_defs[e["funptr"]["name"]] = e["funptr"]
            elif "enum" in e:
                self.enums.append(e["enum"])
            elif "function" in e:
                f = dict(e["function"])
                f["_manager"] = e["_manager"]
                if e.get("api") == "carbon":
                    continue        # not in Mac OS 9's interfaces as Retro68 builds them
                if f.get("variants"):
                    # trap-bit variants (NewHandle, NewHandleClear...): one call
                    # each, without the trap-bit arguments
                    base = [a for a in (f.get("args") or [])
                            if not str(a.get("register", "")).startswith("TrapBit")]
                    for v in f["variants"]:
                        g = dict(f)
                        g["name"] = v
                        g["args"] = base
                        g.pop("variants")
                        self.functions.append(g)
                    continue
                self.functions.append(f)
        self._layouts = {}

    # --- types ---

    def resolve(self, t, depth=0):
        """Follow typedefs to a base spelling (keeping pointer stars)."""
        t = t.strip()
        if depth > 20:
            return t
        const = t.startswith("const ")
        core = t[6:].strip() if const else t
        stars = ""
        while core.endswith("*"):
            stars += "*"
            core = core[:-1].strip()
        arr = ""
        m = re.match(r"^(.*?)(\[\d+\])$", core)
        if m:
            core, arr = m.group(1).strip(), m.group(2)
        if core in self.typedefs and core not in self.opaque:
            inner = self.resolve(self.typedefs[core], depth + 1)
            return ("const " if const else "") + inner + arr + stars
        return ("const " if const else "") + core + arr + stars

    def scalar(self, t):
        """(size, signed) of a scalar type, or None."""
        r = self.resolve(t)
        if r.startswith("const "):
            r = r[6:]
        return INT_TYPES.get(r)

    def is_opaque(self, t):
        """A Mac object: something the native side only holds and passes
        back (windows, handles, controls...)."""
        t = t.strip()
        if t.startswith("const "):
            return False
        if t in self.opaque:
            return True
        # any typedef chain through an opaque name
        cur = t
        for _ in range(20):
            if cur in self.opaque:
                return True
            if cur not in self.typedefs:
                break
            cur = self.typedefs[cur].strip()
        return False

    def layout(self, name):
        """Mac (68K-aligned) layout of a structure: list of
        (field, kind, mac_offset, info), and its size; None if a field
        cannot be moved."""
        if name in self._layouts:
            return self._layouts[name]
        self._layouts[name] = None  # guards against recursion
        s = self.structs.get(name)
        if s is None:
            return None
        fields = []
        off = 0
        for m in s["members"]:
            if "name" not in m or "type" not in m:
                return None
            f = self.field(m["type"])
            if f is None:
                return None
            kind, size, info = f
            align = 1 if size == 1 or kind in ("bytes",) else 2
            off = (off + align - 1) // align * align
            fields.append((m["name"], kind, off, info))
            off += size
        size = (off + 1) // 2 * 2
        if s.get("size") is not None and s["size"] != size:
            return None
        result = (fields, size)
        self._layouts[name] = result
        return result

    def field(self, t):
        """(kind, mac size, info) of a structure member."""
        r = self.resolve(t)
        m = re.match(r"^(.*?)\[(\d+)\]$", r)
        if m:
            base, n = m.group(1).strip(), int(m.group(2))
            sc = INT_TYPES.get(base)
            if sc and sc[0] == 1:
                return ("bytes", n, n)
            sub = self.field(base)
            if sub is None:
                return None
            return ("array", sub[1] * n, (sub, n))
        sc = self.scalar(t)
        if sc:
            return ("scalar", sc[0], sc)
        if self.is_opaque(t):
            return ("object", 4, None)
        base = r.replace("const ", "")
        if base in self.structs:
            lay = self.layout(base)
            if lay is None:
                return None
            return ("struct", lay[1], base)
        return None

    def arg(self, fname, a, notes):
        """How one argument is moved, or None."""
        t = a["type"].strip()
        name = a.get("name", "")
        note = notes.get("args", {}).get("%s.%s" % (fname, name))
        if note == "nullptr":
            return ("null", t)
        if note and note.startswith("bufout:"):
            return ("bufout", t, note[7:])
        if note and note.startswith("bufin:"):
            return ("bufin", t, note[6:])
        if note and note.startswith("u32in:"):
            # an array of 32-bit values (OSTypes) read by the call: each is
            # sent big-endian, at most 64
            return ("u32in", t, note[6:])
        if note == "pstr_out":
            return ("pstr", t, "out")
        if note == "pstr_inout":
            return ("pstr", t, "inout")
        if note == "pstr_in":
            return ("pstr", t, "in")
        sc = self.scalar(t)
        if sc:
            return ("scalar", t, sc)
        if t in ("Ptr", "void*", "const void*", "char*") and not note:
            # memory: a program's pointer means nothing on the Mac, and it
            # has no Mac pointers to give (NewPtr is not offered), so such
            # an argument must be annotated as a buffer, or the call is left
            # out rather than half working (review 2026-12-20)
            return None
        if self.is_opaque(t):
            return ("object", t)
        if t.endswith("UPP") or t in self.funptrs or t == "ProcPtr":
            # callbacks: the types listed in the annotations travel as an
            # ID the app host turns into a trampoline; others must be NULL
            if t in notes.get("callbacks", []):
                return ("cb", t)
            return ("upp", t)
        if t.endswith("*") and self.is_opaque(t[:-1].strip()):
            return ("oref", t)
        if t in ("ConstStringPtr", "ConstStr255Param", "const uint8_t*"):
            return ("pstr", t, "in")
        if t in ("StringPtr", "Str255", "Str63", "Str31"):
            # a string the call fills in; the few that also read it are
            # annotated pstr_inout (sending an unset buffer would read
            # past a small one)
            return ("pstr", t, "out")
        if t in self.structs and self.layout(t):
            return ("sval", t, t)
        r = self.resolve(t)
        if r.endswith("*") and not r.endswith("**"):
            const = r.startswith("const ")
            base = r[6:] if const else r
            base = base[:-1].strip()
            # a typedef'd pointer to a structure (FSSpecPtr) or a "T*"
            if base in self.structs and self.layout(base):
                return ("sref", t, base, "in" if const or note == "in" else "inout")
            sc2 = INT_TYPES.get(base)
            if sc2 and not const:
                # a pointer to bytes is usually an array (GetKeys' KeyMap):
                # only a single value when annotated so
                if sc2[0] == 1 and note != "iref":
                    return None
                return ("iref", t, sc2)
        return None

    def ret(self, t):
        if t is None or t.strip() == "void":
            return ("void", None)
        sc = self.scalar(t)
        if sc:
            return ("scalar", sc)
        if self.is_opaque(t):
            return ("object", None)
        if t in self.structs and self.layout(t):
            return ("sval", t)
        return None

    def callbacks(self):
        """Callback types native code may pass (annotation "callbacks"),
        with how each argument and the result move: [(name, ret, plan)]."""
        out = []
        for name in self.notes.get("callbacks", []):
            d = self.funptr_defs.get(name)
            if d is None:
                raise SystemExit("callback type %s is not in the definitions" % name)
            r = self.ret(d.get("return"))
            plan = []
            for i, a in enumerate(d.get("args") or []):
                a = dict(a)
                a.setdefault("name", "a%d" % i)
                k = self.arg(name, a, {})
                if r is None or k is None or k[0] not in ("scalar", "object", "sref", "iref", "sval"):
                    raise SystemExit("callback type %s: argument %s cannot be moved" % (name, a["name"]))
                plan.append((a["name"], k))
            if r is None or r[0] not in ("void", "scalar", "object"):
                raise SystemExit("callback type %s: its result cannot be moved" % name)
            out.append((name, d, r, plan))
        return out

    def callable(self, exports):
        """The functions that can be called remotely, with their plans."""
        managers = set(self.notes.get("managers", []))
        exclude = set(self.notes.get("exclude", []))
        out = []
        seen = set()
        for f in self.functions:
            name = f["name"]
            if name in seen or name in exclude or f["_manager"] not in managers:
                continue
            if name not in exports:
                continue
            r = self.ret(f.get("return"))
            if r is None:
                continue
            plan = []
            ok = True
            for i, a in enumerate(f.get("args") or []):
                a = dict(a)
                a.setdefault("name", "a%d" % i)
                p = self.arg(name, a, self.notes)
                if p is None:
                    ok = False
                    break
                plan.append((a["name"], p))
            if not ok:
                continue
            seen.add(name)
            out.append((f, r, plan))
        return out


# --- C text helpers ---

def host_type(model, t):
    """The native spelling of a type: the same names (the header defines
    them all), with opaque objects as pointers to incomplete structs."""
    return t.strip()


def enum_value(v, prev):
    if v is None:
        return prev + 1, str(prev + 1)
    if isinstance(v, int):
        return v, str(v)
    s = str(v).strip()
    m = re.match(r"^'(.{4})'$", s)
    if m:
        n = 0
        for ch in m.group(1):
            n = n * 256 + (ord(ch) & 0xFF)
        return n, "0x%08XU" % n
    if not re.match(r"^[-+0-9xXa-fA-FuUlL <>()|&~]+$", s.replace("(int)", "")):
        return None, None
    try:
        n = int(eval(s.replace("(int)", "").rstrip("uUlL"), {}, {}))   # "1 << 3" and the like
        return n, s.replace("(int)", "")
    except Exception:
        return None, None


def numbers(path, names):
    """Stable function numbers: keep the registry's, add new ones."""
    reg = {}
    if os.path.exists(path):
        for line in open(path):
            p = line.split()
            if len(p) == 2:
                reg[p[1]] = int(p[0])
    nxt = max(reg.values(), default=0x0FF) + 1
    for n in sorted(names):
        if n not in reg:
            reg[n] = nxt
            nxt += 1
    return reg


SLOT = 4


def pad4(n):
    return (n + 3) // 4 * 4


def gen_header(model, calls, reg, pseudo):
    lines = []
    w = lines.append
    w("/* Generated by tools/encoreos/toolboxgen.py from Multiversal Interfaces")
    w("   (MIT). Do not edit. EncoreOS native SDK, remote Toolbox ABI %d. */" % ABI)
    w("#ifndef ENCORE_TOOLBOX_GEN_H")
    w("#define ENCORE_TOOLBOX_GEN_H")
    w("")
    w("#include <stdint.h>")
    w("#include <stddef.h>")
    w("#include <stdbool.h>")
    w("")
    w("#ifdef __cplusplus")
    w('extern "C" {')
    w("#endif")
    w("")
    w("#define pascal")
    w("")
    # opaque objects first, then typedefs in dependency order
    # the same type under the names Apple's classic headers give it
    # (WindowPtr is a GrafPtr, so SetPort(window) works, as in C++)
    aliases = model.notes.get("opaque_alias", {})
    for o in sorted(model.opaque):
        if o not in aliases:
            w("typedef struct EncoreMac_%s *%s;" % (o, o))
    done = set(o for o in model.opaque if o not in aliases)
    while len(done) < len(model.opaque):
        progress = False
        for o in sorted(aliases):
            if o not in done and aliases[o] in done:
                w("typedef %s %s;" % (aliases[o], o))
                done.add(o)
                progress = True
        if not progress:
            raise SystemExit("opaque_alias: a cycle or an unknown type")
    w("")
    emitted = set(model.opaque) | set(INT_TYPES) | {"void"}
    cbdefs = {n: model.funptr_defs[n] for n in model.notes.get("callbacks", [])}

    def base_of(t):
        return re.sub(r"\[\d+\]$", "", t.replace("const ", "").replace("*", "").strip())

    def emit_type(name, stack=()):
        """Emit name (and what it needs) if it can be written; types that
        cannot are left out, and so are the calls that would need them."""
        if name in emitted or name in stack:
            return
        stack = stack + (name,)
        if name in cbdefs:
            # a callback native code may pass: a plain C function pointer
            d = cbdefs[name]
            deps = [d.get("return") or "void"] + [a["type"] for a in d.get("args") or []]
            for t in deps:
                emit_type(base_of(t), stack)
            if any(base_of(t) not in emitted for t in deps):
                return
            emitted.add(name)
            proc = name[:-3] + "ProcPtr" if name.endswith("UPP") else name + "Proc"
            args = ", ".join("%s %s" % (a["type"].strip(), a.get("name") or "a%d" % i)
                             for i, a in enumerate(d.get("args") or [])) or "void"
            w("typedef %s (*%s)(%s);" % ((d.get("return") or "void").strip(), proc, args))
            w("typedef %s %s;" % (proc, name))
            return
        if name.endswith("UPP") or name.endswith("ProcPtr") or name in model.funptrs:
            # other callbacks: opaque, NULL only
            emitted.add(name)
            w("typedef struct EncoreUPP_%s *%s;" % (name, name))
            return
        if name in model.structs:
            if model.layout(name) is None:
                return
            members = model.structs[name]["members"]
            for m in members:
                emit_type(base_of(m["type"]), stack)
            if any(base_of(m["type"]) not in emitted for m in members):
                return
            emitted.add(name)
            w("typedef struct %s {" % name)
            for m in members:
                t = m["type"].strip()
                mm = re.match(r"^(.*?)(\[\d+\])$", t)
                if mm:
                    w("    %s %s%s;" % (mm.group(1).strip(), m["name"], mm.group(2)))
                else:
                    w("    %s %s;" % (t, m["name"]))
            w("} %s;" % name)
            return
        if name in model.typedefs:
            t = model.typedefs[name]
            base = base_of(t)
            emit_type(base, stack)
            mm = re.match(r"^(.*?)\[(\d+)\]$", t)
            if base in emitted:
                emitted.add(name)
                if mm:
                    w("typedef %s %s[%s];" % (mm.group(1).strip(), name, mm.group(2)))
                else:
                    w("typedef %s %s;" % (t, name))
            elif "*" in t:
                # a pointer to something not described: keep the name usable
                emitted.add(name)
                w("typedef void *%s;" % name)

    needed = set()
    for f, r, plan in calls:
        if f.get("return"):
            needed.add(base_of(f["return"]))
        for a in f.get("args") or []:
            needed.add(base_of(a["type"]))
    needed.update(cbdefs)
    for p in pseudo:
        for tok in re.findall(r"[A-Za-z_][A-Za-z0-9_]*", p["proto"]):
            if tok in model.typedefs or tok in model.structs:
                needed.add(tok)
    for n in sorted(needed):
        emit_type(n)
    missing = sorted(n for n in needed if n not in emitted)
    if missing:
        raise SystemExit("types needed by calls but not writable: %s" % ", ".join(missing))
    w("")
    # constants
    seen = set()
    for en in model.enums:
        prev = -1
        items = []
        for v in en["values"]:
            v = dict(v)
            if "=" in v["name"]:     # "kNavCBOpenSelection = 0x80000000" in the definitions
                v["name"], v["value"] = [x.strip() for x in v["name"].split("=", 1)]
            if not re.match(r"^[A-Za-z_][A-Za-z0-9_]*$", v["name"]):
                continue
            n, text = enum_value(v.get("value"), prev)
            if n is None:
                break          # an expression we cannot check: leave the rest out
            prev = n
            if v["name"] in seen:
                continue
            seen.add(v["name"])
            items.append("    %s = %s" % (v["name"], text))
        if items:
            w("enum {")
            w(",\n".join(items))
            w("};")
    w("")
    for f, r, plan in calls:
        w(prototype(model, f, plan) + ";")
    w("")
    for p in pseudo:
        w(p["proto"] + ";")
    w("")
    w("/* Callbacks: pass a function of the ProcPtr type. NewXxxUPP and")
    w("   DisposeXxxUPP exist so Mac code compiles unchanged; a function is")
    w("   its own UPP here. */")
    for name in cbdefs:
        stem = name[:-3] if name.endswith("UPP") else name
        w("#define New%s(p) ((%s)(p))" % (name, name))
        w("#define Dispose%s(u) ((void)(u))" % name)
        w("#define New%sProc(p) ((%s)(p))" % (stem, name))
    w("")
    w("#ifdef __cplusplus")
    w("}")
    w("#endif")
    w("#endif")
    return "\n".join(lines) + "\n"


def prototype(model, f, plan):
    ret = (f.get("return") or "void").strip()
    args = []
    for (name, p), a in zip(plan, f.get("args") or []):
        t = a["type"].strip()
        mm = re.match(r"^(.*?)(\[\d+\])$", t)
        if mm:
            args.append("%s %s%s" % (mm.group(1), name, mm.group(2)))
        else:
            args.append("%s %s" % (t, name))
    return "%s %s(%s)" % (ret, f["name"], ", ".join(args) or "void")


# --- conversion of structures between the host and the Mac layout ---

def gen_struct_codecs(model, names):
    """put_S(uint8_t *mac, const S *host) and get_S(S *host, const uint8_t *mac)."""
    out = []
    done = set()

    def need(name):
        if name in done:
            return
        fields, size = model.layout(name)
        for fname, kind, off, info in fields:
            if kind == "struct":
                need(info)
            if kind == "array" and info[0][0] == "struct":
                need(info[0][2])
        done.add(name)
        put = ["static void put_%s(uint8_t *m, const %s *h)" % (name, name), "{"]
        get = ["static void get_%s(%s *h, const uint8_t *m)" % (name, name), "{"]
        for fname, kind, off, info in fields:
            put.extend(field_code(kind, info, "m + %d" % off, "h->%s" % fname, True))
            get.extend(field_code(kind, info, "m + %d" % off, "h->%s" % fname, False))
        put.append("    (void)m; (void)h;")
        get.append("    (void)m; (void)h;")
        put.append("}")
        get.append("}")
        out.extend(put)
        out.extend(get)

    for n in sorted(names):
        need(n)
    return out


def field_code(kind, info, mac, host, put):
    if kind == "scalar":
        size, signed = info
        if put:
            return ["    ew%d(%s, (uint%d_t)(%s));" % (size * 8, mac, size * 8, host)]
        cast = ("int%d_t" if signed else "uint%d_t") % (size * 8)
        return ["    %s = (%s)er%d(%s);" % (host, cast, size * 8, mac)]
    if kind == "object":
        if put:
            return ["    ew32(%s, (uint32_t)(uintptr_t)(%s));" % (mac, host)]
        return ["    %s = (void *)(uintptr_t)er32(%s);" % (host, mac)]
    if kind == "bytes":
        if put:
            return ["    memcpy(%s, %s, %d);" % (mac, host, info)]
        return ["    memcpy(%s, %s, %d);" % (host, mac, info)]
    if kind == "struct":
        if put:
            return ["    put_%s(%s, &%s);" % (info, mac, host)]
        return ["    get_%s(&%s, %s);" % (info, host, mac)]
    if kind == "array":
        (sk, ssize, sinfo), n = info
        lines = ["    for (int i_ = 0; i_ < %d; i_++) {" % n]
        lines.extend("    " + x for x in field_code(sk, sinfo, "(%s) + i_ * %d" % (mac, ssize),
                                                    "%s[i_]" % host, put))
        lines.append("    }")
        return lines
    raise ValueError(kind)


def struct_names_used(model, calls):
    names = set()
    for f, r, plan in calls:
        if r[0] == "sval":
            names.add(r[1])
        for _, p in plan:
            if p[0] == "sval":
                names.add(p[2])
            if p[0] == "sref":
                names.add(p[2])
    return names


def gen_native(model, calls, reg):
    """libencore's side: marshal the arguments, call, unmarshal."""
    o = []
    w = o.append
    w("/* Generated by tools/encoreos/toolboxgen.py. Do not edit. */")
    w('#include "Encore/Toolbox.h"')
    w('#include "encore_frame.h"')
    w("#include <string.h>")
    w("")
    cbl = model.callbacks()
    o.extend(gen_struct_codecs(model, struct_names_used(model, calls + [(d, r, pl) for _, d, r, pl in cbl])))
    w("")
    o.extend(gen_native_callbacks(model, cbl))
    w("")
    for f, r, plan in calls:
        name = f["name"]
        num = reg[name]
        outs = any(p[0] in ("bufout", "oref") for _, p in plan) or any(p[0] in ("sref", "iref", "pstr") and (len(p) < 4 or p[-1] != "in") and
                   not (p[0] == "pstr" and p[2] == "in") for _, p in plan)
        cbs = {n: i + 1 for i, n in enumerate(model.notes.get("callbacks", []))}
        reply = (r[0] != "void" or outs or any(p[0] == "cb" for _, p in plan) or
                 name in model.notes.get("callback_calls", []))
        if name in model.notes.get("local", []):
            continue          # computed in the program (libencore/local.c)
        proto = prototype(model, f, plan)
        if name in model.notes.get("chunked", []):
            # libencore's own FSRead/FSWrite split large buffers and call this
            proto = proto.replace(" %s(" % name, " encore_whole_%s(" % name, 1)
        w(proto)
        w("{")
        w("    EncoreCall c_;")
        w("    encore_begin(&c_, %d, %d);" % (num, 1 if reply else 0))
        for an, p in plan:
            k = p[0]
            if k == "scalar":
                w("    encore_put32(&c_, (uint32_t)(int32_t)%s);" % an)
            elif k == "object":
                w("    encore_put32(&c_, (uint32_t)(uintptr_t)%s);" % an)
            elif k == "null":
                w("    (void)%s;" % an)
                w("    encore_put32(&c_, 0);")
            elif k == "sval":
                size = model.layout(p[2])[1]
                w("    { uint8_t *m_ = encore_space(&c_, %d); put_%s(m_, &%s); }" % (pad4(size), p[2], an))
            elif k == "sref":
                size = model.layout(p[2])[1]
                w("    encore_put32(&c_, %s != NULL);" % an)
                w("    if (%s) { uint8_t *m_ = encore_space(&c_, %d); put_%s(m_, %s); }" % (an, pad4(size), p[2], an))
            elif k == "iref":
                size = p[2][0]
                w("    encore_put32(&c_, %s != NULL);" % an)
                w("    if (%s) encore_put32(&c_, (uint32_t)(int32_t)*%s);" % (an, an))
            elif k == "pstr":
                # only the string's own bytes travel (length byte first),
                # whatever the size of the caller's buffer (Str63, Str31)
                if p[2] == "in":
                    w("    encore_put_pstr(&c_, %s);" % an)
                elif p[2] == "out":
                    w("    encore_put32(&c_, %s != NULL);" % an)
                else:
                    w("    encore_put32(&c_, %s != NULL);" % an)
                    w("    if (%s) encore_put_pstr(&c_, %s);" % (an, an))
            elif k == "bufin":
                w("    encore_put_buf(&c_, %s, (uint32_t)(%s));" % (an, p[2]))
            elif k == "u32in":
                w("    { int n_ = %s ? (int)(%s) : 0; if (n_ < 0) n_ = 0; if (n_ > 64) n_ = 64;" % (an, p[2]))
                w("      encore_put32(&c_, (uint32_t)n_);")
                w("      for (int i_ = 0; i_ < n_; i_++) encore_put32(&c_, (uint32_t)%s[i_]); }" % an)
            elif k == "bufout":
                w("    uint32_t %s_n_ = (uint32_t)(%s);" % (an, p[2]))
                w("    encore_put32(&c_, %s_n_);" % an)
            elif k == "upp":
                w("    if (%s) encore_unsupported(\"%s: callbacks of type %s are not available\");" % (an, name, p[1]))
                w("    encore_put32(&c_, 0);")
            elif k == "cb":
                w("    encore_put32(&c_, encore_cb_ref(%d, (void (*)(void))%s));" % (cbs[p[1]], an))
            elif k == "oref":
                w("    encore_put32(&c_, %s != NULL);" % an)
                w("    if (%s) encore_put32(&c_, (uint32_t)(uintptr_t)*%s);" % (an, an))
        if not reply:
            w("    encore_send(&c_);")
            w("}")
            w("")
            continue
        w("    encore_call(&c_);")
        # the app host reserves output buffers while it reads the arguments,
        # so they come first in the result, before the return value
        for an, p in plan:
            if p[0] == "bufout":
                w("    const uint8_t *%s_src_ = encore_take(&c_, encore_pad4(%s_n_));" % (an, an))
        rt = (f.get("return") or "void").strip()
        if r[0] == "scalar":
            w("    %s r_ = (%s)(int32_t)encore_get32(&c_);" % (rt, rt))
        elif r[0] == "object":
            w("    %s r_ = (%s)(uintptr_t)encore_get32(&c_);" % (rt, rt))
        elif r[0] == "sval":
            size = model.layout(r[1])[1]
            w("    %s r_; get_%s(&r_, encore_take(&c_, %d));" % (rt, r[1], pad4(size)))
        for an, p in plan:
            k = p[0]
            if k == "sref" and p[3] == "inout":
                size = model.layout(p[2])[1]
                w("    if (%s) get_%s(%s, encore_take(&c_, %d));" % (an, p[2], an, pad4(size)))
            elif k == "iref":
                size, signed = p[2]
                cast = ("int%d_t" if signed else "uint%d_t") % (size * 8)
                w("    if (%s) *%s = (%s)encore_get32(&c_);" % (an, an, cast))
            elif k == "pstr" and p[2] != "in":
                w("    if (%s) { const uint8_t *s_ = encore_take(&c_, 1); memcpy(%s, s_, (size_t)s_[0] + 1);"
                  " encore_take(&c_, encore_pad4((uint32_t)s_[0] + 1) - 1); }" % (an, an))
            elif k == "oref":
                w("    if (%s) *%s = (void *)(uintptr_t)encore_get32(&c_);" % (an, an))
        for an, p in plan:
            if p[0] == "bufout":
                # only what the call filled: a count it hands back (FSRead's
                # *count) limits the copy, so the rest of the buffer is kept
                lim = "%s_n_" % an
                if p[2].startswith("*") and re.match(r"^\*[A-Za-z_]\w*$", p[2]):
                    lim = "(%s && (uint32_t)%s < %s_n_ ? (uint32_t)%s : %s_n_)" % (
                        p[2][1:], p[2], an, p[2], an)
                w("    memcpy(%s, %s_src_, %s);" % (an, an, lim))
        w("    encore_end(&c_);")
        if r[0] != "void":
            w("    return r_;")
        w("}")
        w("")
    return "\n".join(o) + "\n"


CB_SLOTS = 16


def cb_proc(name):
    return name[:-3] + "ProcPtr" if name.endswith("UPP") else name + "Proc"


def cb_arg_size(model, p):
    """Bytes an argument takes in a CALLBACK frame, and its write-back."""
    k = p[0]
    if k in ("scalar", "object"):
        return 4, 0
    if k == "sval":
        return pad4(model.layout(p[2])[1]), 0
    if k == "sref":
        n = pad4(model.layout(p[2])[1])
        return 4 + n, (0 if p[3] == "in" else n)
    if k == "iref":
        return 8, 4
    raise SystemExit("callback argument kind %s" % k)


def gen_native_callbacks(model, cbl):
    """encore_cb_invoke: run a native callback for a CALLBACK frame.

    CALLBACK body:  type (32) | id (32) | arguments
      scalar, object: 32 bits; struct by value: its Mac bytes (padded);
      pointer to a struct or integer: present (32), then the value.
    CALLBACK_RESULT body: status (32) | result (32) | for each pointer
      argument that was present and is not const: its value again."""
    o = []
    w = o.append
    w("/* Callbacks (CALLBACK frames): %s */" % ", ".join(n for n, _, _, _ in cbl))
    w("int encore_cb_invoke(uint32_t type, void (*fn)(void), const uint8_t *a, const uint8_t *e,")
    w("                     uint8_t *res, uint32_t cap, uint32_t *n)")
    w("{")
    w("    uint8_t *q = res;")
    w("    (void)a; (void)e;")
    w("    switch (type) {")
    for i, (name, d, r, plan) in enumerate(cbl):
        need = 4 + sum(cb_arg_size(model, p)[1] for _, p in plan)
        w("    case %d: { /* %s */" % (i + 1, name))
        w("        if (cap < %d) return -2;" % need)
        args = []
        post = []
        for j, ((an, p), a) in enumerate(zip(plan, d.get("args") or [])):
            v = "a%d" % j
            t = a["type"].strip()
            k = p[0]
            if k == "scalar":
                w("        if (e - a < 4) return -2;")
                w("        %s %s = (%s)(int32_t)er32(a); a += 4;" % (t, v, t))
                args.append(v)
            elif k == "object":
                w("        if (e - a < 4) return -2;")
                w("        %s %s = (%s)(uintptr_t)er32(a); a += 4;" % (t, v, t))
                args.append(v)
            elif k == "sval":
                n = pad4(model.layout(p[2])[1])
                w("        if (e - a < %d) return -2;" % n)
                w("        %s %s; get_%s(&%s, a); a += %d;" % (p[2], v, p[2], v, n))
                args.append(v)
            elif k == "sref":
                n = pad4(model.layout(p[2])[1])
                w("        if (e - a < 4) return -2;")
                w("        %s %s_v; int %s_p = (int)er32(a); a += 4;" % (p[2], v, v))
                w("        if (%s_p) { if (e - a < %d) return -2; get_%s(&%s_v, a); a += %d; }" % (v, n, p[2], v, n))
                args.append("%s_p ? &%s_v : NULL" % (v, v))
                if p[3] != "in":
                    post.append("        if (%s_p) { put_%s(q, &%s_v); q += %d; }" % (v, p[2], v, n))
            elif k == "iref":
                size, signed = p[2]
                ct = ("int%d_t" if signed else "uint%d_t") % (size * 8)
                w("        if (e - a < 4) return -2;")
                w("        %s %s_v = 0; int %s_p = (int)er32(a); a += 4;" % (ct, v, v))
                w("        if (%s_p) { if (e - a < 4) return -2; %s_v = (%s)er32(a); a += 4; }" % (v, v, ct))
                args.append("%s_p ? (%s)&%s_v : NULL" % (v, t, v))
                post.append("        if (%s_p) { ew32(q, (uint32_t)(int32_t)%s_v); q += 4; }" % (v, v))
        call = "((%s)fn)(%s)" % (cb_proc(name), ", ".join(args))
        if r[0] == "void":
            w("        %s;" % call)
            w("        ew32(q, 0); q += 4;")
        elif r[0] == "object":
            w("        ew32(q, (uint32_t)(uintptr_t)%s); q += 4;" % call)
        else:
            w("        ew32(q, (uint32_t)(int32_t)%s); q += 4;" % call)
        o.extend(post)
        w("        break;")
        w("    }")
    w("    default:")
    w("        return -1;")
    w("    }")
    w("    *n = (uint32_t)(q - res);")
    w("    return 0;")
    w("}")
    return o


def gen_host_callbacks(model, cbl):
    """Trampolines: Mac code calls a routine descriptor made for a slot; the
    slot's function sends a CALLBACK frame for the program's function and
    serves the program's calls until the CALLBACK_RESULT comes back."""
    o = []
    w = o.append
    for i, (name, d, r, plan) in enumerate(cbl):
        proc = cb_proc(name)
        rt = (d.get("return") or "void").strip()
        params = []
        names = []
        for j, a in enumerate(d.get("args") or []):
            params.append("%s a%d" % (a["type"].strip(), j))
            names.append("a%d" % j)
        plist = ", ".join(params) or "void"
        w("/* %s */" % name)
        w("static uint32_t ah_cbid_%s[%d];" % (name, CB_SLOTS))
        w("static %s ah_cbupp_%s[%d];" % (name, name, CB_SLOTS))
        w("static %s ah_cbr_%s(int slot%s)" % (rt, name, "".join(", " + x for x in params)))
        w("{")
        w("    AHOut o_;")
        w("    AHIn r_;")
        w("    ah_cb_begin(&o_, %d, ah_cbid_%s[slot]);" % (i + 1, name))
        for j, (an, p) in enumerate(plan):
            v = "a%d" % j
            k = p[0]
            if k == "scalar":
                w("    ah_put32(&o_, (uint32_t)(int32_t)%s);" % v)
            elif k == "object":
                w("    ah_put32(&o_, (uint32_t)%s);" % v)
            elif k == "sval":
                w("    ah_put(&o_, &%s, %d);" % (v, model.layout(p[2])[1]))
                n = model.layout(p[2])[1]
                if pad4(n) != n:
                    w("    ah_out_space(&o_, %d);" % (pad4(n) - n))
            elif k == "sref":
                n = model.layout(p[2])[1]
                w("    ah_put32(&o_, %s != NULL);" % v)
                w("    if (%s) { ah_put(&o_, %s, %d); ah_out_space(&o_, %d); }" % (v, v, n, pad4(n) - n))
            elif k == "iref":
                w("    ah_put32(&o_, %s != NULL);" % v)
                w("    if (%s) ah_put32(&o_, (uint32_t)(int32_t)*%s);" % (v, v))
        w("    ah_cb_call(&o_, &r_);")
        if r[0] == "void":
            w("    (void)ah_get32(&r_);")
        elif r[0] == "object":
            w("    %s v_ = (%s)ah_get32(&r_);" % (rt, rt))
        else:
            w("    %s v_ = (%s)(int32_t)ah_get32(&r_);" % (rt, rt))
        for j, (an, p) in enumerate(plan):
            v = "a%d" % j
            if p[0] == "sref" and p[3] != "in":
                n = model.layout(p[2])[1]
                w("    if (%s) memcpy((void *)%s, ah_take(&r_, %d), %d);" % (v, v, pad4(n), n))
            elif p[0] == "iref":
                size, signed = p[2]
                ct = ("int%d_t" if signed else "uint%d_t") % (size * 8)
                w("    if (%s) *%s = (%s)ah_get32(&r_);" % (v, v, ct))
        w("    ah_cb_end();")
        if r[0] != "void":
            w("    return v_;")
        w("}")
        for k in range(CB_SLOTS):
            w("static pascal %s ah_cbt_%s_%d(%s) { %sah_cbr_%s(%d%s); }" % (
                rt, name, k, plist, "" if rt == "void" else "return ", name, k,
                "".join(", " + x for x in names)))
        w("static %s const ah_cbp_%s[%d] = {" % (proc, name, CB_SLOTS))
        w("    " + ", ".join("ah_cbt_%s_%d" % (name, k) for k in range(CB_SLOTS)))
        w("};")
        w("static %s ah_cb_%s(uint32_t id)" % (name, name))
        w("{")
        w("    int k;")
        w("    if (id == 0) return NULL;")
        w("    if (id == 0xFFFFFFFFu) return (%s)-1L;" % name)
        w("    for (k = 0; k < %d; k++)" % CB_SLOTS)
        w("        if (ah_cbid_%s[k] == id) return ah_cbupp_%s[k];" % (name, name))
        w("    for (k = 0; k < %d; k++)" % CB_SLOTS)
        w("        if (ah_cbid_%s[k] == 0) {" % name)
        w("            ah_cbupp_%s[k] = New%s(ah_cbp_%s[k]);" % (name, name, name))
        w("            ah_cbid_%s[k] = id;" % name)
        w("            return ah_cbupp_%s[k];" % name)
        w("        }")
        w('    ah_cb_full("%s");' % name)
        w("    return NULL;")
        w("}")
        w("")
    # the pseudo calls reach the trampolines through this
    w("void *ah_cb_upp(uint32_t type, uint32_t id)")
    w("{")
    w("    switch (type) {")
    for i, (name, _, _, _) in enumerate(cbl):
        w("    case %d: return (void *)ah_cb_%s(id);" % (i + 1, name))
    w("    }")
    w("    return NULL;")
    w("}")
    w("")
    return o


def gen_callback_numbers(model, reg=None):
    """The callback type numbers and the highest call number, shared by
    both sides' hand-written code."""
    o = ["/* Generated by tools/encoreos/toolboxgen.py. Do not edit. */",
         "/* Callback types (annotations.yaml \"callbacks\"): CALLBACK frame numbers. */",
         "#ifndef ENCORE_CALLBACKS_GEN_H", "#define ENCORE_CALLBACKS_GEN_H"]
    for i, n in enumerate(model.notes.get("callbacks", [])):
        o.append("#define ENCORE_CB_%s %d" % (n, i + 1))
    o.append("#define ENCORE_CB_SLOTS %d" % CB_SLOTS)
    if reg:
        o.append("/* the highest call number: the two sides compare it in HELLO */")
        o.append("#define ENCORE_CALL_MAX %d" % max(reg.values()))
    o.append("#endif")
    return "\n".join(o) + "\n"


def gen_dispatch(model, calls, reg):
    """The app host's side (PowerPC, Retro68 headers): unpack, call, pack."""
    o = []
    w = o.append
    w("/* Generated by tools/encoreos/toolboxgen.py. Do not edit. */")
    w('#include "apphost.h"')
    w("")
    o.extend(gen_host_callbacks(model, model.callbacks()))
    w("/* calls that change the menu bar: the app host's default menus go first */")
    w("int ah_changes_menu_bar(uint32_t fn)")
    w("{")
    w("    switch (fn) {")
    names = {f["name"]: reg[f["name"]] for f, _, _ in calls}
    for n in model.notes.get("menu_bar_calls", []):
        if n in names:
            w("    case %d: /* %s */" % (names[n], n))
    w("        return 1;")
    w("    }")
    w("    return 0;")
    w("}")
    w("")
    w("int ah_dispatch_generated(uint32_t fn, AHIn *in, AHOut *out)")
    w("{")
    w("    switch (fn) {")
    for f, r, plan in calls:
        name = f["name"]
        w("    case %d: { /* %s */" % (reg[name], name))
        callargs = []
        post = []
        for i, (an, p) in enumerate(plan):
            k = p[0]
            v = "a%d" % i
            t = p[1]
            if k in ("scalar", "object", "null"):
                w("        uint32_t %s = ah_get32(in);" % v)
                callargs.append("(%s)%s" % (t, v) if k != "object" else "(%s)(uintptr_t)%s" % (t, v))
            elif k == "sval":
                size = model.layout(p[2])[1]
                w("        %s %s; memcpy(&%s, ah_take(in, %d), sizeof %s);" % (t, v, v, pad4(size), v))
                callargs.append(v)
            elif k == "sref":
                size = model.layout(p[2])[1]
                w("        uint8_t %s_b[%d]; int %s_p = (int)ah_get32(in);" % (v, pad4(size), v))
                w("        if (%s_p) memcpy(%s_b, ah_take(in, %d), %d);" % (v, v, pad4(size), pad4(size)))
                callargs.append("%s_p ? (%s)(void *)%s_b : NULL" % (v, t, v))
                if p[3] == "inout":
                    post.append("        if (%s_p) ah_put(out, %s_b, %d);" % (v, v, pad4(size)))
            elif k == "iref":
                size, signed = p[2]
                ct = ("int%d_t" if signed else "uint%d_t") % (size * 8)
                w("        %s %s_v; int %s_p = (int)ah_get32(in);" % (ct, v, v))
                w("        if (%s_p) %s_v = (%s)ah_get32(in);" % (v, v, ct))
                callargs.append("%s_p ? (%s)&%s_v : NULL" % (v, t, v))
                post.append("        if (%s_p) ah_put32(out, (uint32_t)(int32_t)%s_v);" % (v, v))
            elif k == "pstr":
                if p[2] == "in":
                    w("        const unsigned char *%s = ah_take_pstr(in);" % v)
                    if t in ("Str255", "Str63", "Str31"):
                        t = "unsigned char *"       # an array type cannot be a cast
                    callargs.append("(%s)%s" % (t, v))
                else:
                    if t in ("Str255", "Str63", "Str31"):
                        t = "unsigned char *"
                    w("        unsigned char %s_b[256]; int %s_p = (int)ah_get32(in);" % (v, v))
                    w("        memset(%s_b, 0, sizeof %s_b);" % (v, v))
                    if p[2] == "inout":
                        w("        if (%s_p) { const unsigned char *s_ = ah_take_pstr(in);"
                          " memcpy(%s_b, s_, (size_t)s_[0] + 1); }" % (v, v))
                    callargs.append("%s_p ? (%s)%s_b : NULL" % (v, t, v))
                    post.append("        if (%s_p) { ah_put(out, %s_b, (uint32_t)%s_b[0] + 1u);"
                                " ah_out_space(out, (((uint32_t)%s_b[0] + 4u) & ~3u) - ((uint32_t)%s_b[0] + 1u)); }" % (v, v, v, v, v))
            elif k == "bufin":
                w("        uint32_t %s_n; const void *%s = ah_take_buf(in, &%s_n);" % (v, v, v))
                callargs.append("(%s)%s" % (t, v))
            elif k == "u32in":
                w("        uint32_t %s_b[64]; uint32_t %s_n = ah_get32(in);" % (v, v))
                w("        if (%s_n > 64) %s_n = 64;" % (v, v))
                w("        for (uint32_t i_ = 0; i_ < %s_n; i_++) %s_b[i_] = ah_get32(in);" % (v, v))
                callargs.append("(%s)%s_b" % ("OSType *" if t == "SFTypeList" else t, v))
            elif k == "bufout":
                w("        uint32_t %s_n = ah_get32(in); void *%s = ah_out_space(out, %s_n);" % (v, v, v))
                callargs.append("(%s)%s" % (t, v))
            elif k == "upp":
                w("        (void)ah_get32(in);")
                callargs.append("(%s)NULL" % t)
            elif k == "cb":
                w("        uint32_t %s = ah_get32(in);" % v)
                callargs.append("ah_cb_%s(%s)" % (p[1], v))
            elif k == "oref":
                w("        uint32_t %s_v; int %s_p = (int)ah_get32(in);" % (v, v))
                w("        if (%s_p) %s_v = ah_get32(in);" % (v, v))
                callargs.append("%s_p ? (%s)(void *)&%s_v : NULL" % (v, t, v))
                post.append("        if (%s_p) ah_put32(out, %s_v);" % (v, v))
        w("        if (in->bad || out->bad) return -2;")
        call = "%s(%s)" % (name, ", ".join(callargs))
        if name in model.notes.get("event_hook", []):
            # Apple events reach the app host's handlers before the program
            # sees the event (sdk/apphost/apphost.c, ah_event_hook)
            ev = [i for i, (an, p) in enumerate(plan) if p[0] == "sref" and p[2] == "EventRecord"]
            if r[0] == "scalar" and ev:
                w("        { int32_t r_ = (int32_t)%s; if (a%d_p) ah_event_hook((EventRecord *)(void *)a%d_b);"
                  " ah_put32(out, (uint32_t)r_); }" % (call, ev[0], ev[0]))
                o.extend(post)
                w("        return 0;")
                w("    }")
                continue
        if r[0] == "void":
            w("        %s;" % call)
        elif r[0] in ("scalar",):
            w("        ah_put32(out, (uint32_t)(int32_t)%s);" % call)
        elif r[0] == "object":
            w("        ah_put32(out, (uint32_t)(uintptr_t)%s);" % call)
        elif r[0] == "sval":
            size = model.layout(r[1])[1]
            w("        { %s r_ = %s; uint8_t b_[%d]; memset(b_, 0, sizeof b_); memcpy(b_, &r_, sizeof r_); ah_put(out, b_, %d); }"
              % (f["return"], call, pad4(size), pad4(size)))
        o.extend(post)
        w("        return 0;")
        w("    }")
    w("    default:")
    w("        return -1;")
    w("    }")
    w("}")
    return "\n".join(o) + "\n"


def load_exports(path):
    names = set()
    if path and os.path.exists(path):
        for line in open(path):
            p = line.split()
            if len(p) >= 2 and p[0] in ("InterfaceLib", "AppearanceLib", "ControlsLib",
                                        "MenusLib", "WindowsLib", "DialogsLib", "FontManager"):
                names.add(p[1])
    return names


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("defs")
    ap.add_argument("toolbox", help="sdk/toolbox: annotations.yaml, exports.txt, numbers.txt, pseudo.yaml")
    ap.add_argument("out")
    a = ap.parse_args(argv)
    notes = yaml.safe_load(open(os.path.join(a.toolbox, "annotations.yaml")))
    pseudo = yaml.safe_load(open(os.path.join(a.toolbox, "pseudo.yaml"))) or []
    model = Model(load_defs(a.defs), notes)
    exports = load_exports(os.path.join(a.toolbox, "exports.txt"))
    calls = model.callable(exports)
    reg = numbers(os.path.join(a.toolbox, "numbers.txt"), [f["name"] for f, _, _ in calls])
    for p in pseudo:
        reg[p["name"]] = p["number"]
    os.makedirs(a.out, exist_ok=True)
    with open(os.path.join(a.out, "Toolbox.h"), "w") as fh:
        fh.write(gen_header(model, calls, reg, pseudo))
    with open(os.path.join(a.out, "toolbox_calls.c"), "w") as fh:
        fh.write(gen_native(model, calls, reg))
    with open(os.path.join(a.out, "dispatch.c"), "w") as fh:
        fh.write(gen_dispatch(model, calls, reg))
    with open(os.path.join(a.out, "callbacks.h"), "w") as fh:
        fh.write(gen_callback_numbers(model, reg))
    with open(os.path.join(a.toolbox, "numbers.txt"), "w") as fh:
        for n, num in sorted(reg.items(), key=lambda x: x[1]):
            if not any(p["name"] == n for p in pseudo):
                fh.write("%d %s\n" % (num, n))
    with open(os.path.join(a.toolbox, "available.txt"), "w") as fh:
        for f, _, _ in sorted(calls, key=lambda x: (x[0]["_manager"], x[0]["name"])):
            fh.write("%s %s\n" % (f["_manager"], f["name"]))
        for p in pseudo:
            fh.write("Encore %s\n" % p["name"])
    print("%d calls (+%d EncoreOS accessors)" % (len(calls), len(pseudo)), file=sys.stderr)
    return 0


if __name__ == "__main__":
    sys.exit(main())
