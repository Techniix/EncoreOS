#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Drive a running QEMU over QMP for manual and soak tests.

    vmctl.py shot FILE.png | key K [K...] | type TEXT | click X Y | dclick X Y
             drag X1 Y1 X2 Y2 | move X Y | hold KEY SECONDS | hmp CMD | quit
             pad INDEX "connect 1" | "button N 0|1" | "axis N VALUE" [...]

The QMP socket is $VMCTL_QMP (default /tmp/inst.sock). Pointer positions
are screen pixels of a 1024x768 guest (virtio-tablet absolute axes).
"""
import os, sys, time
from pathlib import Path
sys.path.insert(0, str(Path(__file__).resolve().parents[3] / "tools"))
from encoreos.oracle import qemu  # noqa: E402
m = qemu.QMP(Path(os.environ.get("VMCTL_QMP", "/tmp/inst.sock")))
def ev(e): r=m.command("input-send-event", events=e); assert "error" not in r, r
def keys(ks):
    for k in ks: ev([{"type":"key","data":{"down":True,"key":{"type":"qcode","data":k}}}]); time.sleep(0.04)
    for k in reversed(ks): ev([{"type":"key","data":{"down":False,"key":{"type":"qcode","data":k}}}]); time.sleep(0.04)
    time.sleep(0.3)
def abs_(x,y):  # x,y in screen pixels of 1024x768
    ev([{"type":"abs","data":{"axis":"x","value":int(x*32767/1024)}},{"type":"abs","data":{"axis":"y","value":int(y*32767/768)}}])
cmd=sys.argv[1]
if cmd=="shot":
    out = Path(sys.argv[2]).resolve()
    ppm = out.with_suffix(".ppm")
    m.command("screendump", filename=str(ppm)); time.sleep(1)
    from PIL import Image; Image.open(ppm).save(out); ppm.unlink()
elif cmd=="key": keys(sys.argv[2:])
elif cmd=="type":
    for ch in sys.argv[2]:
        if ch==":": keys(["shift","semicolon"]); continue
        k={" ":"spc","-":"minus",".":"dot","/":"slash"}.get(ch, ch.lower())
        keys(["shift",k] if ch.isupper() else [k])
elif cmd in ("click","dclick"):
    abs_(float(sys.argv[2]),float(sys.argv[3])); time.sleep(0.2)
    for i in range(2 if cmd=="dclick" else 1):
        for d in (True,False): ev([{"type":"btn","data":{"down":d,"button":"left"}}]); time.sleep(0.08)
elif cmd=="drag":   # drag X1 Y1 X2 Y2
    x1,y1,x2,y2=map(float,sys.argv[2:6]); abs_(x1,y1); time.sleep(0.2)
    ev([{"type":"btn","data":{"down":True,"button":"left"}}]); time.sleep(0.2)
    for i in range(1,11): abs_(x1+(x2-x1)*i/10, y1+(y2-y1)*i/10); time.sleep(0.05)
    time.sleep(0.2); ev([{"type":"btn","data":{"down":False,"button":"left"}}])
elif cmd=="move": abs_(float(sys.argv[2]),float(sys.argv[3]))
elif cmd=="hold":   # hold KEY SECONDS
    k=sys.argv[2]
    ev([{"type":"key","data":{"down":True,"key":{"type":"qcode","data":k}}}]); time.sleep(float(sys.argv[3]))
    ev([{"type":"key","data":{"down":False,"key":{"type":"qcode","data":k}}}])
elif cmd=="hmp":    # human monitor command, e.g. "info blockstats"
    print(m.command("human-monitor-command", **{"command-line": " ".join(sys.argv[2:])}).get("return", ""))
elif cmd=="pad":    # drive macrt's virtual USB game pad INDEX (usb-encore-pad "inject")
    want = int(sys.argv[2])
    def walk(path, depth=0):
        if depth > 6: return
        for p in m.command("qom-list", path=path).get("return", []):
            if not p["type"].startswith("child<"): continue
            child = path.rstrip("/") + "/" + p["name"]
            if p["type"] == "child<usb-encore-pad>":
                if m.command("qom-get", path=child, property="index").get("return") == want:
                    return child
            else:
                found = walk(child, depth + 1)
                if found: return found
    pad = walk("/machine")
    if not pad: sys.exit(f"no usb-encore-pad with index {want}")
    for v in sys.argv[3:]:
        r = m.command("qom-set", path=pad, property="inject", value=v)
        if "error" in r: sys.exit(r["error"].get("desc", str(r)))
elif cmd=="quit": m.command("quit")
