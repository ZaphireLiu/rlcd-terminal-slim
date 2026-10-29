#!/usr/bin/env python3
"""用真实 Vikunja 任务数据在 PC 上预览界面（与 main/ui.c 布局一致）。

用法: preview_ui.py font16.h tasks.json out.png [行距=24] [每页行数]
tasks.json 为 /api/v1/tasks 的原始响应（数组）
"""
import json
import re
import sys
import time
from datetime import datetime
from PIL import Image

W, H = 400, 300
HEADER_H, ROW_Y0, ROW_H = 26, 30, 24
# 可选参数：4=行距(默认24)，5=每页行数(默认按可用高度算)
if len(sys.argv) > 4:
    ROW_H = int(sys.argv[4])
ROW_COUNT = int(sys.argv[5]) if len(sys.argv) > 5 else (H - 32 - ROW_Y0) // ROW_H
COL_MARK, COL_DATE, COL_TITLE = 6, 24, 80
FOOTER_Y = H - 22
WD = "日一二三四五六"

hdr = open(sys.argv[1]).read()
src = open(sys.argv[1].replace('.h', '.c')).read() if sys.argv[1].endswith('.h') else hdr
blob = bytes(int(x) for x in re.search(r'_blob\[\d+\] = \{(.*?)\};', src, re.S).group(1).replace('\n', '').split(',') if x.strip())
idx = [tuple(int(v) for v in m) for m in re.findall(r'\{(\d+),(\d+),(\d+),(\d+)\}', src.split('_index')[1])]
PIX = int(re.search(r'#define FONT\d+_H\s+(\d+)', hdr).group(1))
FONT = {cp: (off, w, adv) for cp, off, w, adv in idx}

img = Image.new('1', (W, H), 1)
px = img.load()


def put(x, y, white):
    if 0 <= x < W and 0 <= y < H:
        px[x, y] = 1 if white else 0


def fill(x, y, w, h, white):
    for j in range(h):
        for i in range(w):
            put(x + i, y + j, white)


def text(x, y, s, max_w=0, white=False, strike=False):
    limit = x + max_w if max_w > 0 else 1 << 20
    x0 = x
    for ch in s:
        g = FONT.get(ord(ch))
        if not g:
            x += PIX
            continue
        off, w, adv = g
        if x + adv > limit:
            break
        nb = (w + 7) // 8
        for row in range(PIX):
            for b in range(nb):
                byte = blob[off + row * nb + b]
                for bit in range(8):
                    if byte & (1 << bit):
                        put(x + b * 8 + bit, y + row, white)
        x += adv
    if strike:
        for i in range(x0, x):
            put(i, y + PIX // 2 - 1, white)
    return x


def width(s):
    return sum(FONT[ord(c)][2] for c in s if ord(c) in FONT)


CFG_TAG = sys.argv[6] if len(sys.argv) > 6 else "CFG:CFG"
BANNER = sys.argv[7] if len(sys.argv) > 7 else ""

tasks = json.load(open(sys.argv[2]))
now = time.time()
items = []
for t in tasks:
    due = t.get("due_date", "")
    if not due or due.startswith("0001-01-01"):
        continue
    if t.get("done"):
        continue        # 固件只向服务端要未完成任务
    dt = datetime.fromisoformat(due)
    items.append((dt.timestamp(), dt, t["title"], bool(t.get("done"))))
items.sort()

# 表头
fill(0, 0, W, HEADER_H, False)
text(8, 3, "待办", white=True)
today = datetime.now()
hs = "%02d-%02d 周%s" % (today.month, today.day, WD[today.weekday() + 1 if today.weekday() < 6 else 0])
hs = "%02d-%02d 周%s" % (today.month, today.day, WD[(today.weekday() + 1) % 7])
text(W - 8 - width(hs), 3, hs, white=True)
fill(0, HEADER_H, W, 1, False)

shown = 0
for ep, dt, title, done in items:
    if shown >= ROW_COUNT:
        break
    y = ROW_Y0 + shown * ROW_H
    overdue = (not done) and ep < now
    if done:
        text(COL_MARK, y, "✓")
    elif overdue:
        text(COL_MARK, y, "!")
    else:
        fill(COL_MARK + 4, y + 6, 5, 5, False)
    ds = dt.strftime("%H:%M") if dt.date() == today.date() else dt.strftime("%m-%d")
    text(COL_DATE, y, ds)
    text(COL_TITLE, y, title, W - COL_TITLE - 4, strike=done)
    if shown < ROW_COUNT - 1:
        for x in range(0, W, 4):
            put(x, y + ROW_H - 2, False)
    shown += 1

if BANNER:
    # 横幅：占第 9 行与底栏之间的一行（248..270），前缀 "> "
    by, bx, avail = 248, 8, W - 16
    s = "> " + BANNER
    if width(s) > avail:
        kept = ""
        for ch in s:
            if width(kept + ch) + width("…") > avail:
                break
            kept += ch
        s = kept + "…"
    text(bx, by, s)

fill(0, FOOTER_Y - 6, W, 1, False)
pages = (len(items) + ROW_COUNT - 1) // ROW_COUNT
if pages > 1:
    fs = "%s 共 %d 项 1/%d 页 %s" % (CFG_TAG, len(items), pages,
                                     datetime.now().strftime("%H:%M"))
else:
    fs = "%s 共 %d 项 %s" % (CFG_TAG, len(items), datetime.now().strftime("%H:%M"))
text(6, FOOTER_Y, fs)
ip = "203.0.113.23"
text(W - 6 - width(ip), FOOTER_Y, ip)
img.save(sys.argv[3])
print("rows=%d total=%d -> %s" % (shown, len(items), sys.argv[3]))
