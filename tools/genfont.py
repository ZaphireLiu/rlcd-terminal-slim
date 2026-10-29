#!/usr/bin/env python3
"""生成 1bpp 单色点阵字体（C 头文件），供 RLCD 固件使用。

用法: genfont.py <out.h> <pixel_size> <font.ttf> [fallback.ttf ...]
字符集 = ASCII(0x20-0x7E) + GB2312 全部(《信息交换用汉字编码字符集》6763 汉字 + 符号区)。
第一个字体缺字时自动查后面的回退字体（例如 DroidSansFallback 不含拉丁字母）。
"""
import math
import sys
import freetype

OUT = sys.argv[1]
PIX = int(sys.argv[2])
TTFS = sys.argv[3:]


def charset():
    chars = set(chr(c) for c in range(0x20, 0x7F))
    # GB2312: 符号区 A1A1-A9FE + 一级汉字 B0A1-D7F9 + 二级汉字 D8A1-F7FE
    for hi in list(range(0xA1, 0xAA)) + list(range(0xB0, 0xF8)):
        for lo in range(0xA1, 0xFF):
            try:
                chars.add(bytes([hi, lo]).decode('gb2312'))
            except UnicodeDecodeError:
                pass
    chars.update('·—…“”‘’、。，！？：；（）《》【】「」→←↑↓✓×')
    return chars


def main():
    faces = []
    for p in TTFS:
        f = freetype.Face(p)
        f.set_pixel_sizes(0, PIX)
        faces.append(f)

    # 字格高度必须容得下 ascent + descent，否则字母上/下缘会被裁掉
    asc  = max(f.size.ascender for f in faces) / 64.0
    desc = max(-f.size.descender for f in faces) / 64.0
    CELL = int(math.ceil(asc + desc))
    baseline = int(math.ceil(asc))
    print('asc=%.1f desc=%.1f -> cell=%d baseline=%d' % (asc, desc, CELL, baseline))

    entries = []                            # (cp, w, adv, rows[list of int per row])
    for ch in sorted(charset()):
        face = next((f for f in faces if f.get_char_index(ord(ch)) != 0), None)
        if face is None:
            continue
        face.load_char(ch, freetype.FT_LOAD_TARGET_MONO | freetype.FT_LOAD_RENDER)
        g = face.glyph
        bm = g.bitmap
        pitch = bm.pitch if bm.pitch >= 0 else -bm.pitch
        w = bm.width
        h = bm.rows
        adv = g.advance.x >> 6
        rows = []
        buf = bytes(bm.buffer)
        for y in range(CELL):
            gy = y - baseline + g.bitmap_top   # 目标行 y 对应的位图行
            bits = 0
            if 0 <= gy < h and w > 0:
                for x in range(w):
                    byte = buf[gy * pitch + (x >> 3)]
                    if byte & (0x80 >> (x & 7)):
                        bits |= 1 << x          # 低位在左，便于输出
            rows.append(bits)
        if w == 0:
            continue
        entries.append((ord(ch), w, adv if adv > 0 else w, rows))

    blob = []
    index = []
    off = 0
    for cp, w, adv, rows in entries:
        nbytes = (w + 7) // 8
        for r in rows:
            for b in range(nbytes):
                blob.append((r >> (8 * b)) & 0xFF)
        index.append((cp, off, w, adv))
        off += nbytes * CELL

    with open(OUT, 'w') as f:
        f.write('// 由 tools/genfont.py 自动生成，勿手工修改\n')
        f.write('// 源字体: %s  像素高: %d  ASCII+GB2312  字形数: %d  位图: %d 字节\n'
                % ('+'.join(p.split('/')[-1] for p in TTFS), PIX, len(entries), len(blob)))
        f.write('#pragma once\n#include <stdint.h>\n\n')
        f.write('#define FONT%d_H       %d\n' % (PIX, CELL))
        f.write('#define FONT%d_BASELINE %d\n' % (PIX, baseline))
        f.write('#define FONT%d_COUNT   %d\n\n' % (PIX, len(entries)))
        f.write('typedef struct { uint32_t cp; uint32_t off; uint8_t w; uint8_t adv; } font%d_glyph_t;\n\n' % PIX)
        f.write('extern const uint8_t font%d_blob[%d];\n' % (PIX, len(blob)))
        f.write('extern const font%d_glyph_t font%d_index[%d];\n' % (PIX, PIX, len(index)))

    src_out = OUT[:-2] + '.c' if OUT.endswith('.h') else OUT + '.c'
    with open(src_out, 'w') as f:
        f.write('// 由 tools/genfont.py 自动生成，勿手工修改\n')
        f.write('#include "%s"\n\n' % OUT.split('/')[-1])
        f.write('const uint8_t font%d_blob[%d] = {\n' % (PIX, len(blob)))
        for i in range(0, len(blob), 24):
            f.write(','.join(str(b) for b in blob[i:i + 24]) + ',\n')
        f.write('};\n\n')
        f.write('const font%d_glyph_t font%d_index[%d] = {\n' % (PIX, PIX, len(index)))
        for cp, o, w, adv in index:
            f.write('{%d,%d,%d,%d},\n' % (cp, o, w, adv))
        f.write('};\n')
    print('glyphs=%d blob=%dB -> %s + %s' % (len(entries), len(blob), OUT, src_out))


main()
