# SPDX-License-Identifier: GPL-2.0-or-later
"""The part of `encoreos icon` that the EncoreOS image has.

    python3 -m encoreos.icons app APP OUT.icns [--cache DIR] [--no-badge] [--own]

encored runs it for icons.for_app (the full command-line tool is not in
the image).
"""
import argparse
import sys
from pathlib import Path

from .lookup import icon_for_app


def main(argv=None) -> int:
    p = argparse.ArgumentParser(prog="encoreos.icons")
    a = p.add_subparsers(dest="cmd", required=True).add_parser("app")
    a.add_argument("app")
    a.add_argument("out")
    a.add_argument("--cache")
    a.add_argument("--no-badge", action="store_true")
    a.add_argument("--own", action="store_true", help="the artwork as it is, without the classic look")
    o = p.parse_args(argv)
    family, source = icon_for_app(o.app, Path(o.cache) if o.cache else None, linux_badge=not o.no_badge,
                                  classic=not o.own)
    Path(o.out).write_bytes(family.encode())
    print(f"{o.out}: from {source}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
