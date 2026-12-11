# -*- coding: utf-8 -*-
"""
从系统 TTF 生成 6x8 点阵字库（ASCII 0x20~0x7E），输出 C 数组。
同时输出一张放大预览图，肉眼确认每个字符是否可辨。

做法：把每个字符渲染进 6x8 的格子，按"列"打包（每列 1 字节，bit0 在上），
这正是 SSD1306 显存的组织方式，刷屏时可以直接 memcpy。
"""
import io
import os
from PIL import Image, ImageDraw, ImageFont

OUT_C = r"D:\A_Projects\WORK\Word\FM_Monitor\Core\Src\oled_font.c"
OUT_PNG = r"D:\A_Projects\WORK\Word\FM_Monitor\Docs\font_preview.png"

CANDIDATES = [
    (r"C:\Windows\Fonts\consola.ttf", 8),
    (r"C:\Windows\Fonts\lucon.ttf", 8),
    (r"C:\Windows\Fonts\cour.ttf", 8),
    (r"C:\Windows\Fonts\consolab.ttf", 8),
]

W, H = 6, 8
FIRST, LAST = 0x20, 0x7E


def render_char(font, ch):
    """把单个字符渲染成 6x8 的位图，返回 6 个字节（按列，bit0 = 最上一行）"""
    img = Image.new("L", (W, H), 0)
    dr = ImageDraw.Draw(img)
    # 先量一下包围盒，做一次平移让它尽量居中（6x8 太小，位置差一像素就很难看）
    bbox = dr.textbbox((0, 0), ch, font=font)
    w = bbox[2] - bbox[0]
    h = bbox[3] - bbox[1]
    x = max(0, (W - w) // 2 - bbox[0])
    y = max(0, (H - h) // 2 - bbox[1])
    dr.text((x, y), ch, font=font, fill=255)

    px = img.load()
    cols = []
    for cx in range(W):
        b = 0
        for cy in range(H):
            if px[cx, cy] > 110:
                b |= (1 << cy)
        cols.append(b)
    return cols


def try_font(path, size):
    font = ImageFont.truetype(path, size)
    glyphs = []
    for code in range(FIRST, LAST + 1):
        ch = chr(code)
        if ch == " ":
            glyphs.append([0] * W)
            continue
        glyphs.append(render_char(font, ch))
    # 质量打分：非空字符的墨点总数，太少=糊，太多=粘连
    ink = sum(bin(b).count("1") for g in glyphs for b in g)
    return glyphs, ink


def preview(glyphs, path):
    scale = 6
    cols = 32
    rows = (len(glyphs) + cols - 1) // cols
    img = Image.new("RGB", (cols * (W + 1) * scale, rows * (H + 2) * scale), (20, 20, 24))
    dr = ImageDraw.Draw(img)
    for idx, g in enumerate(glyphs):
        ox = (idx % cols) * (W + 1) * scale
        oy = (idx // cols) * (H + 2) * scale
        for cx in range(W):
            for cy in range(H):
                if g[cx] & (1 << cy):
                    dr.rectangle([ox + cx * scale, oy + cy * scale,
                                  ox + (cx + 1) * scale - 1, oy + (cy + 1) * scale - 1],
                                 fill=(190, 235, 255))
    img.save(path)


def emit_c(glyphs, path):
    lines = []
    lines.append("/*")
    lines.append(" * oled_font.c —— 6x8 点阵字库（ASCII 0x20~0x7E）")
    lines.append(" * 本文件由 Docs/gen_font.py 从系统等宽字体自动生成，手动改没意义。")
    lines.append(" * 每个字符 6 字节，字节内 bit0 是最上一行，与 SSD1306 显存列组织一致。")
    lines.append(" */")
    lines.append('#include "bsp_oled.h"')
    lines.append("")
    lines.append("const uint8_t oled_font6x8[OLED_FONT_CHARS][OLED_FONT_W] = {")
    for i, g in enumerate(glyphs):
        code = FIRST + i
        disp = chr(code)
        if disp == "\\":
            disp = "backslash"
        elif disp == "'":
            disp = "quote"
        elif disp == "*":
            disp = "star"
        lines.append("    { %s },   /* 0x%02X '%s' */" %
                     (", ".join("0x%02X" % b for b in g), code, disp))
    lines.append("};")
    lines.append("")
    io.open(path, "w", encoding="utf-8", newline="\n").write("\n".join(lines))


def main():
    best = None
    for path, size in CANDIDATES:
        if not os.path.exists(path):
            print("skip (missing):", path)
            continue
        try:
            glyphs, ink = try_font(path, size)
        except Exception as exc:                      # noqa: BLE001
            print("fail:", path, exc)
            continue
        print("%-40s ink=%d" % (os.path.basename(path), ink))
        if best is None or ink > best[0]:
            best = (ink, path, glyphs)

    if best is None:
        raise SystemExit("没有可用字体")

    ink, path, glyphs = best
    print("选用:", path, "ink=", ink)
    os.makedirs(os.path.dirname(OUT_C), exist_ok=True)
    os.makedirs(os.path.dirname(OUT_PNG), exist_ok=True)
    emit_c(glyphs, OUT_C)
    preview(glyphs, OUT_PNG)
    print("写出:", OUT_C)
    print("预览:", OUT_PNG)


if __name__ == "__main__":
    main()
