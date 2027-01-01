#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""下载 ECDICT ecdict.csv（GitHub 直连不通，逐个尝试镜像；支持 gzip 缓存）。

用法: python tools/fetch_ecdict.py
输出: tools/ecdict.csv
"""
import gzip
import os
import sys
import time
import urllib.request

HERE = os.path.dirname(os.path.abspath(__file__))
TMP = os.path.join(HERE, "ecdict.dl")
DEST = os.path.join(HERE, "ecdict.csv")

MIRRORS = [
    "https://gh-proxy.com/https://raw.githubusercontent.com/skywind3000/ECDICT/master/ecdict.csv",
    "https://ghproxy.net/https://raw.githubusercontent.com/skywind3000/ECDICT/master/ecdict.csv",
    "https://ghproxy.cc/https://raw.githubusercontent.com/skywind3000/ECDICT/master/ecdict.csv",
    "https://gh.llkk.cc/https://raw.githubusercontent.com/skywind3000/ECDICT/master/ecdict.csv",
]


def try_download(url: str) -> bool:
    req = urllib.request.Request(url, headers={"User-Agent": "Mozilla/5.0"})
    try:
        r = urllib.request.urlopen(req, timeout=30)
    except Exception as e:
        print("  connect fail:", repr(e)[:80], flush=True)
        return False

    total = int(r.headers.get("Content-Length") or 0)
    print(f"  size {total/1e6:.2f} MB", flush=True)
    done = 0
    t0 = time.time()
    last = 0
    with open(TMP, "wb") as f:
        try:
            while True:
                chunk = r.read(128 * 1024)
                if not chunk:
                    break
                f.write(chunk)
                done += len(chunk)
                if done - last >= 2 * 1024 * 1024:
                    last = done
                    sp = done / 1e6 / max(time.time() - t0, 0.001)
                    print(f"  {done/1e6:.1f}/{total/1e6:.1f} MB  {sp:.2f} MB/s", flush=True)
        except Exception as e:
            print("  read fail:", repr(e)[:80], flush=True)
            return False
        finally:
            r.close()

    if total and done != total:
        print(f"  short: {done} != {total}", flush=True)
        return False

    with open(TMP, "rb") as f:
        magic = f.read(2)
    if magic == b"\x1f\x8b":
        print("  gzip, decompressing...", flush=True)
        try:
            with gzip.open(TMP, "rb") as gz, open(DEST, "wb") as out:
                while True:
                    b = gz.read(1024 * 1024)
                    if not b:
                        break
                    out.write(b)
        except Exception as e:
            print("  gunzip fail:", repr(e)[:80], flush=True)
            return False
        os.remove(TMP)
    else:
        os.replace(TMP, DEST)

    with open(DEST, "rb") as f:
        head = f.read(48)
    print("  head:", head, flush=True)
    if not head.startswith(b"word,"):
        print("  unexpected content", flush=True)
        return False
    return True


def main() -> int:
    for i, url in enumerate(MIRRORS):
        print(f"[{i+1}/{len(MIRRORS)}] {url[:60]}", flush=True)
        if try_download(url):
            print("DONE", DEST, os.path.getsize(DEST), flush=True)
            return 0
    print("ALL MIRRORS FAILED", flush=True)
    return 1


if __name__ == "__main__":
    raise SystemExit(main())
