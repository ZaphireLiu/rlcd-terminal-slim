#!/usr/bin/env python3
"""在 PC 上把生成的 1bpp 字体渲染成 PNG，用于烧板前肉眼校验字形/位序。
用法: preview.py font16.h out.png
"""
import re
import sys
from PIL import Image

W, H = 400, 300
hdr = open(sys.argv[1]).read()

src = open(sys.argv[1].replace('.h', '.c')).read() if sys.argv[1].endswith('.h') else hdr
blob = bytearray(int(x) for x in re.search(r'_blob\[\d+\] = \{(.*?)\};', src, re.S).group(1).replace('\n', '').split(',') if x.strip())
idx = [tuple(int(v) for v in m) for m in re.findall(r'\{(\d+),(\d+),(\d+),(\d+)\}', src.split('_index')[1])]
PIX = int(re.search(r'#define FONT\d+_H\s+(\d+)', hdr).group(1))
BASELINE = int(re.search(r'_BASELINE (\d+)', hdr).group(1))
FONT = {cp: (off, w, adv) for cp, off, w, adv in idx}

img = Image.new('1', (W, H), 1)      # 1 = 白
px = img.load()


def draw_text(x, y, s, invert=False):
    for ch in s:
        g = FONT.get(ord(ch))
        if not g:
            x += PIX
            continue
        off, w, adv = g
        nb = (w + 7) // 8
        for row in range(PIX):
            for b in range(nb):
                byte = blob[off + row * nb + b]
                for bit in range(8):
                    if byte & (1 << bit):
                        cx = x + b * 8 + bit
                        cy = y + row
                        if 0 <= cx < W and 0 <= cy < H:
                            px[cx, cy] = 0 if not invert else 1
        x += adv
    return x


# 模拟界面
img.paste(0, (0, 0, W, 26))                           # 标题栏反色
draw_text(8, 4, 'Vikunja 待办  10-29 周四', invert=True)
draw_text(250, 4, '共 49 项', invert=True)
y = 32
rows = [
    ('07-30', '整理本周待办清单', True),
    ('08-05', '准备周会汇报材料', True),
    ('10-29', '核对项目文档与交付清单', False),
    ('10-30', '更新知识库条目', False),
    ('11-02', '预约设备巡检', False),
    ('10-31', '给绿植浇水', False),
]
for date, title, done in rows:
    draw_text(6, y, date)
    t = ('✓ ' if done else '· ') + title
    draw_text(64, y, t[:22])
    y += 20
draw_text(6, 210, 'WiFi 已连接 203.0.113.23   更新于 07:32')
draw_text(6, 232, 'HTTP 200  49 tasks / 12 shown')
draw_text(6, 256, 'next refresh in 300s')
img.save(sys.argv[2])
print('ok', sys.argv[2])
