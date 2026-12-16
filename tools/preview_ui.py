#!/usr/bin/env python3
"""用样例/真实 Vikunja 任务数据在 PC 上预览界面（与 main/ui.c 布局一致）。

用法:
  preview_ui.py font.h tasks.json out.png [行距=24] [每页行数]
可选参数:
  --project NAME --project-index 1 --project-count 3
  --weather "多云 23°/15°"
  --battery 0..4 --battery-warning --battery-always 0
  --banner "消息" --offline --refreshing
  --total-undone N --total-due N --now 2026-10-29T09:00:00+08:00
"""
import argparse
import json
import math
import re
import sys
from datetime import datetime
from PIL import Image

W, H = 400, 300
HEADER_H, ROW_Y0, ROW_H = 26, 30, 24
COL_MARK, COL_DATE, COL_TITLE = 6, 24, 80
FOOTER_Y = H - 22
BATT_ICON_W, BATT_ICON_H, BATT_GAP = 26, 12, 8
WD = "日一二三四五六"

ap = argparse.ArgumentParser(add_help=True)
ap.add_argument("font")
ap.add_argument("tasks")
ap.add_argument("out")
ap.add_argument("row_h", nargs="?", type=int, default=ROW_H)
ap.add_argument("rows_arg", nargs="?", type=int, default=None)
ap.add_argument("--rows", type=int, default=None)
ap.add_argument("--project", default=None)
ap.add_argument("--project-index", type=int, default=0)
ap.add_argument("--project-count", type=int, default=0)
ap.add_argument("--weather", default="")
ap.add_argument("--banner", default="")
ap.add_argument("--battery", type=int, default=3)
ap.add_argument("--battery-warning", action="store_true")
ap.add_argument("--battery-always", type=int, default=1)
ap.add_argument("--offline", action="store_true")
ap.add_argument("--refreshing", action="store_true")
ap.add_argument("--total-undone", type=int, default=None)
ap.add_argument("--total-due", type=int, default=None)
ap.add_argument("--page", type=int, default=0)
ap.add_argument("--now", default=None)
args = ap.parse_args()

ROW_H = args.row_h
if args.rows is not None:
    ROW_COUNT = args.rows
elif args.rows_arg is not None:
    ROW_COUNT = args.rows_arg
else:
    ROW_COUNT = 9 if args.banner else 10

hdr = open(args.font).read()
src = open(args.font.replace(".h", ".c")).read() if args.font.endswith(".h") else hdr
blob = bytes(int(x) for x in re.search(r"_blob\[\d+\] = \{(.*?)\};", src, re.S).group(1).replace("\n", "").split(",") if x.strip())
idx = [tuple(int(v) for v in m) for m in re.findall(r"\{(\d+),(\d+),(\d+),(\d+)\}", src.split("_index")[1])]
PIX = int(re.search(r"#define FONT\d+_H\s+(\d+)", hdr).group(1))
FONT = {cp: (off, w, adv) for cp, off, w, adv in idx}

img = Image.new("1", (W, H), 1)
px = img.load()


def put(x, y, white):
    if 0 <= x < W and 0 <= y < H:
        px[x, y] = 1 if white else 0


def fill(x, y, w, h, white):
    for j in range(h):
        for i in range(w):
            put(x + i, y + j, white)


def hline(x, y, w, white):
    for i in range(w):
        put(x + i, y, white)


def frame(x, y, w, h, white):
    hline(x, y, w, white)
    hline(x, y + h - 1, w, white)
    for j in range(h):
        put(x, y + j, white)
        put(x + w - 1, y + j, white)


def text(x, y, s, max_w=0, white=False, strike=False):
    limit = x + max_w if max_w > 0 else 1 << 20
    ell = FONT.get(0x2026)
    ell_w = ell[2] if ell else 0
    x0 = x

    def draw_ellipsis():
        if ell and x + ell_w <= limit:
            off, w, _ = ell
            nb = (w + 7) // 8
            for row in range(PIX):
                for b in range(nb):
                    byte = blob[off + row * nb + b]
                    for bit in range(8):
                        if byte & (1 << bit):
                            put(x + b * 8 + bit, y + row, white)
            return True
        return False

    for i, ch in enumerate(s):
        g = FONT.get(ord(ch))
        adv = (g[2] if g[2] else g[1]) if g else PIX
        last = (i == len(s) - 1)
        if x + adv > limit:
            if draw_ellipsis():
                x += ell_w
            break
        # 后面还有字但放不下“下一个字 + …”时，提前给省略号留位置
        if not last and ell and ell_w and x + adv + ell_w > limit:
            if draw_ellipsis():
                x += ell_w
            break
        if g:
            off, w, _ = g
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
    w = 0
    for c in s:
        g = FONT.get(ord(c))
        w += (g[2] if g[2] else g[1]) if g else PIX
    return w


def battery_icon(x, y, level, warning):
    frame(x, y, 23, BATT_ICON_H, True)
    fill(x + 23, y + 3, 3, 6, True)
    if warning:
        fill(x + 11, y + 2, 2, 5, True)
        fill(x + 11, y + 8, 2, 2, True)
    else:
        for i in range(min(level, 4)):
            fill(x + 2 + i * 5, y + 2, 4, 8, True)


raw = json.load(open(args.tasks))
raw = raw.get("items", []) if isinstance(raw, dict) else raw
now = datetime.fromisoformat(args.now).timestamp() if args.now else datetime.now().timestamp()
now_dt = datetime.fromtimestamp(now)

items = []
for t in raw:
    due = t.get("due_date", "")
    if not due or due.startswith("0001-01-01"):
        continue
    if t.get("done"):
        continue  # 固件只向服务端要未完成任务
    dt = datetime.fromisoformat(due.replace("Z", "+00:00"))
    items.append((dt.timestamp(), dt.astimezone(), t["title"]))
items.sort(key=lambda x: x[0])

# 表头
fill(0, 0, W, HEADER_H, False)
hs = "%02d-%02d 周%s" % (now_dt.month, now_dt.day, WD[(now_dt.weekday() + 1) % 7])
date_w = width(hs)
date_x = W - 8 - date_w
left_w = date_x - 8 - 10
show_batt = args.battery >= 0 and (args.battery_always or args.battery <= 1)
if show_batt:
    battery_icon(date_x - BATT_GAP - BATT_ICON_W, 7, args.battery, args.battery_warning)
    left_w -= BATT_ICON_W + BATT_GAP
if args.project and args.project_count > 0:
    suffix = " %d/%d" % (args.project_index + 1, args.project_count)
    suffix_w = width(suffix)
    name_max = max(left_w - suffix_w, 16)
    x = text(8, 3, args.project, name_max, white=True)
    text(x, 3, suffix, 0, white=True)
else:
    text(8, 3, "待办", left_w, white=True)
text(date_x, 3, hs, 0, white=True)
hline(0, HEADER_H, W, False)

# 列表
today = now_dt.strftime("%m-%d")
today_count = 0
overdue_count = 0
for ep, dt, _title in items:
    if ep < now:
        overdue_count += 1
    elif dt.strftime("%m-%d") == today:
        today_count += 1

pages = max(1, math.ceil(len(items) / ROW_COUNT))
page = args.page
skip = page * ROW_COUNT
shown = 0
for ep, dt, title in items[skip:]:
    if shown >= ROW_COUNT:
        break
    y = ROW_Y0 + shown * ROW_H
    overdue = ep < now
    if overdue:
        text(COL_MARK, y, "!")
    else:
        fill(COL_MARK + 4, y + 6, 5, 5, False)
    ds = dt.strftime("%H:%M") if dt.strftime("%m-%d") == today else dt.strftime("%m-%d")
    text(COL_DATE, y, ds)
    text(COL_TITLE, y, title, W - COL_TITLE - 4)
    if shown < ROW_COUNT - 1:
        for x in range(0, W, 4):
            put(x, y + ROW_H - 2, False)
    shown += 1

if shown == 0:
    empty = "该项目暂无待办" if args.project and args.project_count > 0 else "暂无待办"
    text((W - width(empty)) // 2, H // 2 - 8, empty)

if args.banner:
    text(8, 248, "> " + args.banner, W - 16)

# 底栏
hline(0, FOOTER_Y - 6, W, False)
total_due = args.total_due if args.total_due is not None else len(items)
total_due = max(total_due, len(items))
total_undone = args.total_undone if args.total_undone is not None else len(items)
if total_undone >= 0:
    left = "%d/%d 共%d/%d 今日%d 逾期%d" % (page + 1, pages, total_due, total_undone,
                                             today_count, overdue_count)
else:
    left = "%d/%d 共%d 今日%d 逾期%d" % (page + 1, pages, total_due,
                                         today_count, overdue_count)
text(6, FOOTER_Y, left, W - 12)
info = "PC 离线" if args.offline else ("刷新中" if args.refreshing else args.weather)
if info:
    avail = (W - 12) - width(left) - 8
    if avail >= 40:
        text(W - 6 - avail, FOOTER_Y, info, avail)

img.save(args.out)
print("rows=%d total=%d page=%d/%d -> %s" % (shown, len(items), page + 1, pages, args.out))
