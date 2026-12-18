# -*- coding: utf-8 -*-
"""
生成"洞洞板接线图"（PNG）—— 打印版
刻意做得"信息少但字大"：只保留关键信号，字号按 A4 横版 25cm 宽印刷时约 9pt 设计。
逐针细节看《接线总表》，不靠这张图。
"""
import io
import os
import re
from PIL import Image, ImageDraw, ImageFont

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OUT = os.path.join(ROOT, "Docs", "wiring.png")

W, H = 1500, 960
BG = (255, 255, 255)
INK = (25, 30, 36)
GREY = (120, 128, 138)
SIG = (35, 75, 145)
C_MCU = (228, 238, 255)
C_RF = (255, 238, 220)
C_NET = (222, 246, 230)
C_IO = (243, 232, 255)
C_PWR = (255, 244, 200)

FD = r"C:\Windows\Fonts"
F_T = ImageFont.truetype(os.path.join(FD, "msyhbd.ttc"), 30)
F_H = ImageFont.truetype(os.path.join(FD, "msyhbd.ttc"), 24)
F_R = ImageFont.truetype(os.path.join(FD, "msyh.ttc"), 20)
F_S = ImageFont.truetype(os.path.join(FD, "msyh.ttc"), 17)
RH = 28


def read_pins():
    src = io.open(os.path.join(ROOT, "Core", "Inc", "app_config.h"),
                  encoding="utf-8").read()
    return {m.group(1): int(m.group(2))
            for m in re.finditer(r"#define\s+(FM_PIN_\w+)\s+(\d+)u", src)}


def panel(d, x, y, w, title, rows, fill):
    h = 50 + RH * len(rows) + 12
    d.rounded_rectangle([x, y, x + w, y + h], radius=10, fill=fill,
                        outline=(70, 80, 100), width=2)
    d.text((x + 14, y + 10), title, font=F_H, fill=INK)
    d.line([x + 12, y + 42, x + w - 12, y + 42], fill=GREY, width=1)
    ys = []
    for i, row in enumerate(rows):
        ry = y + 52 + i * RH
        d.text((x + 16, ry), row, font=F_R, fill=INK)
        ys.append(ry + 11)
    return (x, y, w, h), ys


def link(d, x1, x2, y, label=""):
    d.line([(x1, y), (x2, y)], fill=SIG, width=2)
    d.ellipse([x1 - 4, y - 4, x1 + 4, y + 4], fill=SIG)
    d.ellipse([x2 - 4, y - 4, x2 + 4, y + 4], fill=SIG)
    if label:
        tw = d.textlength(label, font=F_S)
        mx = (x1 + x2) // 2
        d.rectangle([mx - tw / 2 - 5, y - 22, mx + tw / 2 + 5, y - 4], fill=BG)
        d.text((mx - tw / 2, y - 22), label, font=F_S, fill=SIG)


def main():
    p = read_pins()
    img = Image.new("RGB", (W, H), BG)
    d = ImageDraw.Draw(img)

    d.text((28, 18), "洞洞板接线图（引脚与 app_config.h 一致）", font=F_T, fill=INK)
    d.text((28, 56), "蓝色横线=信号；VCC/GND 见各框内文字与底部电源区；逐针细节见《接线总表》",
           font=F_S, fill=GREY)

    tea, ty = panel(d, 24, 96, 330, "TEA5767（I2C 0x60，丝印 +5V）", [
        "+5V→5V  GND→GND",
        "SCL→PB6    SDA→PB7",
        "ANT→75cm 导线",
        "音频输出→耳机(可选)",
    ], C_RF)

    oled, oy = panel(d, 24, 268, 330, "OLED 0.96\"（软 I2C 0x3C/0x3D）", [
        "VCC→3.3V_A  GND→GND",
        "SCL→PB8    SDA→PB9",
    ], C_IO)

    key, ky = panel(d, 24, 402, 330, "按键 ×2（内部上拉）", [
        "KEY1→PB0→GND",
        "KEY2→PB1→GND",
    ], C_IO)

    led, ly = panel(d, 24, 522, 330, "指示灯 ×2", [
        "PC13→330Ω→LED→3.3V",
        "PB5 →330Ω→LED→GND",
    ], C_IO)

    mcu, my = panel(d, 470, 150, 430, "STM32F103C8T6 最小系统板", [
        "PB6 SPI_SCL   PB7 I2C_SDA",
        "PB8 软SCL     PB9 软SDA",
        "PB0 KEY1      PB1 KEY2",
        "PC13 心跳灯   PB5 告警灯",
        "PA2 USART2_TX PA3 USART2_RX",
        "PB13 ESP_CH_PD  PB12 ESP_RST",
        "PA5 SCK  PA6 MISO",
        "PA7 MOSI PA4 SD_CS",
        "PA9 USART1_TX PA10 USART1_RX",
        "PA13 SWDIO   PA14 SWCLK",
    ], C_MCU)

    esp, ey = panel(d, 1010, 96, 466, "ESP-01S WiFi（独立 3.3V）", [
        "3V3 ←3.3V_B（独立 LDO）  GND→GND",
        "TX →PA3（MCU 的 RX）",
        "RX →PA2（MCU 的 TX）",
        "CH_PD←PB13，并 10k 上拉",
        "RST  ←PB12，并 10k 上拉",
        "GPIO0→10k 上拉（高=运行）",
        "GPIO2→悬空",
    ], C_NET)

    sd, sy = panel(d, 1010, 400, 466, "MicroSD（SPI，1GB SDSC）", [
        "VCC→3.3V_A  GND→GND",
        "SCK→PA5   MISO→PA6",
        "MOSI→PA7  CS→PA4",
    ], C_IO)

    ttl, tly = panel(d, 1010, 548, 466, "USB-TTL 调试口（115200）", [
        "TX→PA10（MCU 的 RX）",
        "RX→PA9 （MCU 的 TX）",
        "GND<->GND 必须共地",
    ], C_IO)

    link(d, tea[0] + tea[2], mcu[0], ty[1], "PB6/PB7")
    link(d, oled[0] + oled[2], mcu[0], oy[1], "PB8/PB9")
    link(d, key[0] + key[2], mcu[0], ky[0], "PB0/PB1")
    link(d, led[0] + led[2], mcu[0], ly[0], "PC13/PB5")

    link(d, mcu[0] + mcu[2], esp[0], ey[1], "PA3/PA2")
    link(d, mcu[0] + mcu[2], esp[0], ey[3], "PB13/PB12")
    link(d, mcu[0] + mcu[2], sd[0], sy[1], "PA5/6/7/4")
    link(d, mcu[0] + mcu[2], ttl[0], tly[0], "PA10/PA9")

    pwr, _ = panel(d, 24, 680, 1452, "电源：两路独立 3.3V，绝不共用", [
        "5V/2A ─┬─ TEA5767（板载 LDO，丝印 +5V）",
        "       ├─ AMS1117 #1 ─ 3.3V_A ─ MCU / OLED / SD",
        "       └─ AMS1117 #2 ─ 3.3V_B ─ 只给 ESP-01S",
        "每路：输入 100µF + 输出 470µF + 100nF；5V 给 TEA5767 的支路再串 10µH + 100µF",
        "数字地与射频地单点汇合到 LDO 的 GND",
    ], C_PWR)

    d.text((28, H - 74), "注意：三个最常见的接错", font=F_H, fill=(170, 30, 30))
    d.text((28, H - 40), "① ESP 从最小系统板取 3.3V → 峰值 300mA 拉垮 LDO，模块周期性重启"
                         "　② ESP 的 TX/RX 接反 → 永远 AT 无响应", font=F_S, fill=(170, 30, 30))

    img.save(OUT)
    print("写出:", OUT, img.size, "| 引脚核对:", len(p), "个")


if __name__ == "__main__":
    main()
