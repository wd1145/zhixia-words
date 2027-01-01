#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
把 ECDICT 的 ecdict.csv 裁剪成 App 内置的离线词库 dict.json。

用法:
    python tools/build_ecdict.py <ecdict.csv> [--limit 30000] [--out entry/src/main/resources/rawfile/dict.json]

ECDICT: https://github.com/skywind3000/ECDICT  (MIT License)
字段: word, phonetic, definition, translation, pos, collins, oxford, tag, bnc, frq, exchange, detail, audio
"""

import argparse
import csv
import json
import os
import sys

# 考试标签，命中即优先保留
EXAM_TAGS = ("zk", "gk", "cet4", "cet6", "ky", "toefl", "ielts", "gre")

# 常见必须大写的缩写/专有写法（兜底，覆盖 ECDICT 未收录或大小写不规范的情况）
UPPER_CANONICAL = {
    "i": "I", "ok": "OK", "tv": "TV", "usa": "USA", "uk": "UK", "un": "UN",
    "ai": "AI", "dna": "DNA", "rna": "RNA", "cpu": "CPU", "pc": "PC", "cd": "CD",
    "vip": "VIP", "gdp": "GDP", "atm": "ATM", "usb": "USB", "ufo": "UFO",
    "iq": "IQ", "eq": "EQ", "ceo": "CEO", "cfo": "CFO", "bbc": "BBC", "cnn": "CNN",
    "nba": "NBA", "wto": "WTO", "gps": "GPS", "pdf": "PDF", "faq": "FAQ",
    "diy": "DIY", "led": "LED", "nasa": "NASA", "ielts": "IELTS", "toefl": "TOEFL",
    "gre": "GRE", "cet": "CET", "phd": "PhD", "mba": "MBA",
}

# 输出字段尽量短，减小体积
# p=phonetic  t=translation  x=exchange  g=tag  c=collins  o=oxford  b=bnc  f=frq  s=pos
KEEP = ("p", "t", "x", "g", "c", "o", "b", "f", "s")


def clean_text(s: str) -> str:
    if not s:
        return ""
    s = s.replace("\r", "")
    s = s.replace("\\n", "\n")
    # ECDICT 里偶尔有 <br> / <b> 之类
    for tag in ("<br>", "<br/>", "<br />"):
        s = s.replace(tag, "\n")
    s = s.replace("<b>", "").replace("</b>", "")
    lines = [ln.strip() for ln in s.split("\n")]
    lines = [ln for ln in lines if ln]
    return "\n".join(lines)


def parse_int(s: str) -> int:
    try:
        return int(float(s))
    except Exception:
        return 0


def score(row: dict) -> int:
    """越大越优先保留。"""
    s = 0
    tag = (row.get("tag") or "").split()
    for t in tag:
        if t in EXAM_TAGS:
            s += 100
    if parse_int(row.get("collins", "")) >= 3:
        s += 50
    if parse_int(row.get("oxford", "")) == 1:
        s += 50
    bnc = parse_int(row.get("bnc", ""))
    if 0 < bnc <= 10000:
        s += 30
    elif 0 < bnc <= 30000:
        s += 10
    frq = parse_int(row.get("frq", ""))
    if 0 < frq <= 10000:
        s += 30
    elif 0 < frq <= 30000:
        s += 10
    if row.get("translation"):
        s += 5
    return s


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("csv_path")
    ap.add_argument("--limit", type=int, default=30000)
    ap.add_argument("--out", default="entry/src/main/resources/rawfile/dict.json")
    args = ap.parse_args()

    if not os.path.isfile(args.csv_path):
        print("找不到 CSV:", args.csv_path, file=sys.stderr)
        return 2

    rows = []
    total = 0
    with open(args.csv_path, "r", encoding="utf-8-sig", newline="") as f:
        reader = csv.DictReader(f)
        for row in reader:
            total += 1
            word = (row.get("word") or "").strip()
            trans = clean_text(row.get("translation") or "")
            if not word or not trans:
                continue
            if " " in word or len(word) > 32:  # 跳过短语/超长词条
                continue
            rows.append((score(row), word, row, trans))

    rows.sort(key=lambda x: (-x[0], x[1].lower()))
    rows = rows[: args.limit]

    out = {}
    caps = {}
    for _, word, row, trans in rows:
        key = word.lower()
        if key in out:
            continue
        if word != key and (word != word.upper() or key in UPPER_CANONICAL):
            caps.setdefault(key, word)
        item = {
            "p": (row.get("phonetic") or "").strip(),
            "t": trans,
            "x": (row.get("exchange") or "").strip(),
            "g": (row.get("tag") or "").strip(),
            "c": parse_int(row.get("collins", "")),
            "o": parse_int(row.get("oxford", "")),
            "b": parse_int(row.get("bnc", "")),
            "f": parse_int(row.get("frq", "")),
            "s": (row.get("pos") or "").strip(),
        }
        # 去掉空字段
        item = {k: v for k, v in item.items() if v not in ("", 0)}
        out[key] = item

    os.makedirs(os.path.dirname(args.out), exist_ok=True)
    with open(args.out, "w", encoding="utf-8") as f:
        json.dump(out, f, ensure_ascii=False, separators=(",", ":"))

    size = os.path.getsize(args.out)
    print(f"CSV 词条: {total}")
    print(f"保留: {len(out)}")
    print(f"输出: {args.out}  ({size/1024/1024:.2f} MB)")

    caps_path = os.path.join(os.path.dirname(args.out), "caps.json")
    for key, value in UPPER_CANONICAL.items():
        caps.setdefault(key, value)
    caps_sorted = dict(sorted(caps.items()))
    with open(caps_path, "w", encoding="utf-8") as f:
        json.dump(caps_sorted, f, ensure_ascii=False, separators=(",", ":"))
    print(f"大小写表: {caps_path} ({len(caps_sorted)} 词)")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
