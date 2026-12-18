#!/usr/bin/env python3
"""Compare two device-tree dumps (format of devtree-paravirt-openbios.txt):
nodes present in only one, and per common node the properties missing,
extra or different. usage: compare_trees.py A B"""
import sys


def parse(path):
    nodes, cur = {}, None
    for line in open(path, encoding="latin-1"):
        line = line.rstrip("\n")
        if line.startswith("NODE "):
            cur = nodes.setdefault(line[5:], {})
        elif line.startswith("  ") and cur is not None:
            name, rest = line.strip().split(" [", 1)
            length, _, value = rest.partition("]")
            cur[name] = (int(length, 16), value.strip())
    return nodes


a, b = parse(sys.argv[1]), parse(sys.argv[2])
print("only in A:", sorted(set(a) - set(b)))
print("only in B:", sorted(set(b) - set(a)))
for path in [p for p in a if p in b]:
    pa, pb = a[path], b[path]
    lines = []
    for k in pa:
        if k not in pb: lines.append(f"  - {k} {pa[k][1][:48]}")
        elif pa[k] != pb[k]: lines.append(f"  ~ {k}: {pa[k][1][:40]} | {pb[k][1][:40]}")
    for k in pb:
        if k not in pa: lines.append(f"  + {k} {pb[k][1][:48]}")
    if lines:
        print(path)
        print("\n".join(lines))
