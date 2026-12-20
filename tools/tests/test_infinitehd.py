"""Infinite HD fetcher: manifest parsing, download, resume, checks."""
import json
import os

from encoreos import infinitehd as ih


def make(tmp_path, chunks_data, cs=4096):
    names = ["" if d == b"\0" * cs else ih.chunk_name(d) for d in chunks_data]
    total = cs * len(chunks_data)
    js = (f"var e=`Infinite HD`,t={total},n=`{'.'.join(names)}`.split(`.`),r=262144,"
          "i={name:e,totalSize:t,chunks:n,chunkSize:r};export{r as chunkSize};")
    return names, total, js


def test_parse_manifest_real_shape():
    cs = 262144
    names = ["%032x" % i if i % 3 else "" for i in range(8000)]
    js = (f"var e=`Infinite HD`,t=2097152e3,n=`{'.'.join(names)}`.split(`.`),r=262144,"
          "i={name:e,totalSize:t,chunks:n,chunkSize:r};export{r as chunkSize,n as chunks};")
    m = ih.parse_manifest(js)
    assert m["totalSize"] == 2097152000 and m["chunkSize"] == cs and len(m["chunks"]) == 8000
    assert m["chunks"][0] == "" and m["chunks"][1] == "%032x" % 1


def test_fetch_resume_and_bad_chunks(tmp_path, monkeypatch):
    cs = 4096
    data = [b"BD" + bytes([i]) * (cs - 2) for i in range(5)]
    data[2] = b"\0" * cs                      # an all-zero chunk is never fetched
    names = ["" if d == b"\0" * cs else ih.chunk_name(d) for d in data]
    man = {"totalSize": cs * 5, "chunkSize": cs, "chunks": names}
    by_name = {n: d for n, d in zip(names, data) if n}
    calls = []

    def get(url):
        calls.append(url)
        n = url.rsplit("/", 1)[1].split(".")[0]
        if len(calls) == 1:
            return b"garbage"                  # a bad answer is retried
        return by_name[n]

    monkeypatch.setattr(ih.time, "sleep", lambda s: None)
    d = str(tmp_path)
    ih.fetch(d, site="https://example.invalid", get=get, manifest=man)
    img = open(os.path.join(d, ih.IMAGE), "rb").read()
    assert img == b"".join(data)
    assert len(calls) == 5                     # 4 chunks + 1 retry
    st = json.load(open(os.path.join(d, "status.json")))
    assert st["state"] == "ready" and st["done"] == 4 and "Mihai Parparita" in st["message"]
    # again: everything is already there and checked, nothing is fetched
    calls.clear()
    ih.fetch(d, site="https://example.invalid", get=get, manifest=man)
    assert calls == []
