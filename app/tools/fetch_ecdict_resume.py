#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""断点续传 + 多线程分片下载 ECDICT ecdict.csv（GitHub 直连不通时的镜像方案）。

用法: python tools/fetch_ecdict_resume.py
输出: tools/ecdict.csv
"""
import os
import sys
import threading
import time
import urllib.request

HERE = os.path.dirname(os.path.abspath(__file__))
BASE = os.path.join(HERE, "ecdict.dl")
DEST = os.path.join(HERE, "ecdict.csv")
TOTAL = 66009548
THREADS = 8

MIRRORS = [
    "https://ghproxy.net/https://raw.githubusercontent.com/skywind3000/ECDICT/master/ecdict.csv",
    "https://gh-proxy.com/https://raw.githubusercontent.com/skywind3000/ECDICT/master/ecdict.csv",
]

lock = threading.Lock()
done_bytes = 0
t_start = time.time()


def report(n: int) -> None:
    global done_bytes
    with lock:
        done_bytes += n
        if done_bytes // (4 * 1024 * 1024) != (done_bytes - n) // (4 * 1024 * 1024):
            speed = done_bytes / 1e6 / max(time.time() - t_start, 0.001)
            print(f"{done_bytes/1e6:.1f}/{TOTAL/1e6:.1f} MB  {speed:.2f} MB/s", flush=True)


def fetch_seg(idx: int, start: int, end: int) -> None:
    path = os.path.join(HERE, f"ecdict.part{idx}")
    have = os.path.getsize(path) if os.path.exists(path) else 0
    attempts = 0
    while start + have <= end:
        url = MIRRORS[(idx + attempts) % len(MIRRORS)]
        req = urllib.request.Request(
            url,
            headers={"User-Agent": "Mozilla/5.0", "Range": f"bytes={start+have}-{end}"},
        )
        try:
            r = urllib.request.urlopen(req, timeout=30)
            if r.status != 206:
                raise IOError(f"status {r.status}")
            with open(path, "ab") as f:
                while start + have <= end:
                    chunk = r.read(256 * 1024)
                    if not chunk:
                        break
                    f.write(chunk)
                    have += len(chunk)
                    report(len(chunk))
            r.close()
        except Exception as e:
            attempts += 1
            print(f"seg{idx} retry {attempts} at {have/1e6:.1f}MB: {repr(e)[:70]}", flush=True)
            if attempts > 40:
                raise
            time.sleep(0.5)


def main() -> int:
    if os.path.exists(DEST) and os.path.getsize(DEST) == TOTAL:
        print("already complete")
        return 0

    # 已有单流下载的部分，先算作第 0 段起点
    base_have = os.path.getsize(BASE) if os.path.exists(BASE) else 0
    print(f"resume from {base_have/1e6:.1f} MB", flush=True)

    remain = TOTAL - base_have
    step = (remain + THREADS - 1) // THREADS
    threads = []
    for i in range(THREADS):
        s = base_have + i * step
        e = min(TOTAL - 1, s + step - 1)
        if s > e:
            break
        t = threading.Thread(target=fetch_seg, args=(i, s, e))
        t.start()
        threads.append(t)
    for t in threads:
        t.join()

    # 合并：原单流文件 + 各分片
    with open(DEST, "wb") as out:
        if base_have:
            with open(BASE, "rb") as f:
                while True:
                    b = f.read(1024 * 1024)
                    if not b:
                        break
                    out.write(b)
        for i in range(THREADS):
            p = os.path.join(HERE, f"ecdict.part{i}")
            if not os.path.exists(p):
                continue
            with open(p, "rb") as f:
                while True:
                    b = f.read(1024 * 1024)
                    if not b:
                        break
                    out.write(b)
            os.remove(p)

    size = os.path.getsize(DEST)
    with open(DEST, "rb") as f:
        head = f.read(64)
    print(f"size {size} head {head}", flush=True)
    if size != TOTAL or not head.startswith(b"word,"):
        print("BAD FILE", flush=True)
        return 1
    if os.path.exists(BASE):
        os.remove(BASE)
    print("DONE", flush=True)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
