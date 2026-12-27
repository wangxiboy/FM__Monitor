# -*- coding: utf-8 -*-
"""生成《FM 黑电台智能监测系统》简约风格汇报 PPT。

素材：Docs/wiring.png、附件中的 OLED 照片 / ui.py 截图、HOST/pc_monitor/data/spectrum.csv
运行：python Docs/gen_ppt.py  →  Docs/FM_Monitor_汇报.pptx
"""
import csv
import os
import shutil

from PIL import Image, ImageDraw, ImageFont
from pptx import Presentation
from pptx.chart.data import CategoryChartData
from pptx.dml.color import RGBColor
from pptx.enum.shapes import MSO_CONNECTOR, MSO_SHAPE
from pptx.enum.text import MSO_ANCHOR, PP_ALIGN
from pptx.oxml.ns import qn
from pptx.util import Inches, Pt

ROOT = r"D:\A_Projects\WORK\Word\FM_Monitor"
ASSETS = os.path.join(ROOT, "Docs", "ppt_assets")
os.makedirs(ASSETS, exist_ok=True)

# ---------------------------------------------------------------- 配色
INK = "0F172A"
TEXT = "1F2937"
MUTED = "64748B"
FAINT = "94A3B8"
ACCENT = "0E7490"
ACCENT2 = "0EA5E9"
PANEL = "F1F5F9"
PANEL2 = "E0F2FE"
WHITE = "FFFFFF"
RED = "DC2626"

FONT = "Microsoft YaHei"
MONO = "Consolas"

# ---------------------------------------------------------------- 素材准备
src_wiring = os.path.join(ROOT, "Docs", "wiring.png")
src_oled = r"C:\Users\Lenovo\.dsh\attachments\v1\objects\64\64ce1373965b5f750e2afdddff72f9d1086398f754e6389a4625fa66e773ea33"
src_ui = r"C:\Users\Lenovo\.dsh\attachments\v1\objects\8a\8ab467e60714687f21e686876024cf80c172b242ce8b0c9fc0d2ca3fef120b23"
ASSET_WIRING = os.path.join(ASSETS, "wiring.png")
ASSET_OLED = os.path.join(ASSETS, "oled_photo.jpg")
ASSET_UI = os.path.join(ASSETS, "ui_screenshot.png")
ASSET_WL = os.path.join(ASSETS, "whitelist.png")
ASSET_UI_BUILD = os.path.join(ASSETS, "ui_build.png")
ASSET_UI_ALARM = os.path.join(ASSETS, "ui_alarm.png")
ASSET_OLED_ALARM = os.path.join(ASSETS, "oled_alarm.jpg")
ASSET_UI_ALARM2 = os.path.join(ASSETS, "ui_alarm2.png")
shutil.copyfile(src_wiring, ASSET_WIRING)
shutil.copyfile(src_oled, ASSET_OLED)
shutil.copyfile(src_ui, ASSET_UI)

CSV = os.path.join(ROOT, "HOST", "pc_monitor", "data", "spectrum.csv")
rows = list(csv.reader(open(CSV, encoding="utf-8")))
hdr = rows[0]
data_rows = rows[1:]

def fnt(size):
    return ImageFont.truetype(r"C:\Windows\Fonts\msyh.ttc", size)

# -------- 频谱曲线图（最新一行，206 点）
last = data_rows[-1]
vals = [int(x) for x in last[3:3 + 206]]
floor = int(last[2])
W, H = 1800, 760
img = Image.new("RGB", (W, H), "#FFFFFF")
d = ImageDraw.Draw(img)
L, R, T, B = 110, 40, 70, 80
px0, px1 = L, W - R
py0, py1 = T, H - B

def fx(i):
    return px0 + (px1 - px0) * i / 205.0

def fy(v):
    return py1 - (py1 - py0) * max(0, min(15, v)) / 15.0

for lv in (0, 5, 10, 15):
    y = fy(lv)
    d.line([(px0, y), (px1, y)], fill="#E2E8F0", width=2)
    d.text((px0 - 18, y), str(lv), font=fnt(26), fill="#64748B", anchor="rm")
for f in range(88, 107, 2):
    x = px0 + (px1 - px0) * (f * 10 - 875) / 205.0
    d.line([(x, py0), (x, py1)], fill="#F1F5F9", width=2)
    d.text((x, py1 + 18), str(f), font=fnt(26), fill="#64748B", anchor="mt")
d.text((px1, py1 + 18), "108", font=fnt(26), fill="#64748B", anchor="rt")
# 折线
pts = [(fx(i), fy(v)) for i, v in enumerate(vals)]
d.line(pts, fill="#0E7490", width=5, joint="curve")
# 峰值标注（>floor+4 且独立峰/平顶取最右）
peaks = []
for i, v in enumerate(vals):
    if v <= floor + 4:
        continue
    if i > 0 and v < vals[i - 1]:
        continue
    if i < 205 and v <= vals[i + 1]:
        continue
    peaks.append(i)
for i in peaks:
    x, y = fx(i), fy(vals[i])
    d.ellipse([x - 9, y - 9, x + 9, y + 9], fill="#F59E0B", outline="#FFFFFF", width=2)
d.text((36, 14), "最新一轮频谱快照（87.5~108.0 MHz，噪声底 %d 级，黄点＝高于底噪+4 的峰）" % floor,
       font=fnt(30), fill="#334155")
ASSET_CURVE = os.path.join(ASSETS, "spectrum_curve.png")
img.save(ASSET_CURVE)

# -------- 电平随轮次变化（93.4MHz）
col = 3 + (934 - 875)
series = []
for r in data_rows:
    if len(r) > col:
        series.append(int(r[col]))
W2, H2 = 1800, 620
img2 = Image.new("RGB", (W2, H2), "#FFFFFF")
d2 = ImageDraw.Draw(img2)
L2, R2, T2, B2 = 110, 40, 60, 80
px0, px1 = L2, W2 - R2
py0, py1 = T2, H2 - B2
n = len(series)
for lv in (0, 5, 10, 15):
    y = py1 - (py1 - py0) * lv / 15.0
    d2.line([(px0, y), (px1, y)], fill="#E2E8F0", width=2)
    d2.text((px0 - 18, y), str(lv), font=fnt(26), fill="#64748B", anchor="rm")
for k in range(0, n, 60):
    x = px0 + (px1 - px0) * k / max(1, n - 1)
    t = data_rows[k][0]
    d2.text((x, py1 + 18), t[5:10], font=fnt(24), fill="#64748B", anchor="mt")
d2.text((px1, py1 + 18), data_rows[-1][0][:10], font=fnt(24), fill="#64748B", anchor="rt")
# 折线（0 视为丢帧，断开）
seg = []
for k, v in enumerate(series):
    x = px0 + (px1 - px0) * k / max(1, n - 1)
    y = py1 - (py1 - py0) * v / 15.0
    if v == 0:
        if len(seg) > 1:
            d2.line(seg, fill="#0E7490", width=3)
        seg = []
    else:
        seg.append((x, y))
if len(seg) > 1:
    d2.line(seg, fill="#0E7490", width=3)
d2.text((px0, 14), "93.4 MHz 电平随轮次变化（%d 轮实测，HOST/pc_monitor/data/spectrum.csv）" % n,
        font=fnt(30), fill="#334155")
ASSET_TREND = os.path.join(ASSETS, "level_trend.png")
img2.save(ASSET_TREND)

# ---------------------------------------------------------------- pptx 工具
prs = Presentation()
prs.slide_width = Inches(13.333)
prs.slide_height = Inches(7.5)

def set_ea(run, name):
    rpr = run._r.get_or_add_rPr()
    ea = rpr.find(qn("a:ea"))
    if ea is None:
        ea = rpr.makeelement(qn("a:ea"), {})
        rpr.append(ea)
    ea.set("typeface", name)

def add_slide():
    s = prs.slides.add_slide(prs.slide_layouts[6])
    bg = s.background.fill
    bg.solid()
    bg.fore_color.rgb = RGBColor.from_string(WHITE)
    return s

def tb(s, x, y, w, h, text, size=14, bold=False, color=TEXT,
       align=PP_ALIGN.LEFT, font=FONT, ls=1.15, anchor=MSO_ANCHOR.TOP):
    box = s.shapes.add_textbox(Inches(x), Inches(y), Inches(w), Inches(h))
    tf = box.text_frame
    tf.word_wrap = True
    tf.margin_left = tf.margin_right = 0
    tf.margin_top = tf.margin_bottom = 0
    tf.vertical_anchor = anchor
    for i, ln in enumerate(str(text).split("\n")):
        p = tf.paragraphs[0] if i == 0 else tf.add_paragraph()
        p.alignment = align
        p.line_spacing = ls
        r = p.add_run()
        r.text = ln
        r.font.size = Pt(size)
        r.font.bold = bold
        r.font.name = font
        r.font.color.rgb = RGBColor.from_string(color)
        set_ea(r, font)
    return box

def rect(s, x, y, w, h, fill=None, line=None, rounded=True, lw=1.0):
    shape = MSO_SHAPE.ROUNDED_RECTANGLE if rounded else MSO_SHAPE.RECTANGLE
    shp = s.shapes.add_shape(shape, Inches(x), Inches(y), Inches(w), Inches(h))
    if fill:
        shp.fill.solid()
        shp.fill.fore_color.rgb = RGBColor.from_string(fill)
    else:
        shp.fill.background()
    if line:
        shp.line.color.rgb = RGBColor.from_string(line)
        shp.line.width = Pt(lw)
    else:
        shp.line.fill.background()
    shp.shadow.inherit = False
    if rounded:
        try:
            shp.adjustments[0] = 0.10
        except Exception:
            pass
    return shp

def box_text(shp, text, size=12, bold=False, color=INK):
    tf = shp.text_frame
    tf.word_wrap = True
    tf.margin_left = tf.margin_right = Inches(0.05)
    tf.margin_top = tf.margin_bottom = Inches(0.02)
    tf.vertical_anchor = MSO_ANCHOR.MIDDLE
    for i, ln in enumerate(text.split("\n")):
        p = tf.paragraphs[0] if i == 0 else tf.add_paragraph()
        p.alignment = PP_ALIGN.CENTER
        p.line_spacing = 1.0
        r = p.add_run()
        r.text = ln
        r.font.size = Pt(size)
        r.font.bold = bold
        r.font.name = FONT
        r.font.color.rgb = RGBColor.from_string(color)
        set_ea(r, FONT)

def arrow(s, x1, y1, x2, y2, color=ACCENT, w=1.5):
    conn = s.shapes.add_connector(MSO_CONNECTOR.STRAIGHT, Inches(x1), Inches(y1),
                                  Inches(x2), Inches(y2))
    conn.line.color.rgb = RGBColor.from_string(color)
    conn.line.width = Pt(w)
    ln = conn.line._get_or_add_ln()
    tail = ln.makeelement(qn("a:tailEnd"), {"type": "triangle", "w": "med", "len": "med"})
    ln.append(tail)
    return conn

TOTAL_PAGES = 20
_PAGE_NO = [1]   # 封面占第 1 页，header() 每调用一次 +1

def header(s, title, sub=None, idx=None):
    _PAGE_NO[0] += 1
    rect(s, 0.6, 0.42, 0.10, 0.52, fill=ACCENT, rounded=False)
    tb(s, 0.86, 0.34, 11.6, 0.62, title, 26, True, INK)
    if sub:
        tb(s, 0.86, 0.98, 11.8, 0.34, sub, 12.5, False, MUTED)
    tb(s, 0.6, 7.06, 6.0, 0.28, "FM 黑电台智能监测系统 · 题目 C", 8.5, color=FAINT)
    tb(s, 11.4, 7.06, 1.3, 0.28, "%02d / %d" % (_PAGE_NO[0], TOTAL_PAGES), 8.5,
       color=FAINT, align=PP_ALIGN.RIGHT)

def code_block(s, x, y, w, h, text, size=11.5, color="0F766E", bg="F1F5F9"):
    rect(s, x, y, w, h, fill=bg, rounded=False)
    tb(s, x + 0.18, y + 0.12, w - 0.36, h - 0.24, text, size, False, color,
       font=MONO, ls=1.25)

def tag(s, x, y, text, w=2.6, color=ACCENT):
    t = tb(s, x, y, w, 0.34, text, 11.5, True, color)

# ================================================================ 01 封面
s = add_slide()
rect(s, 0.0, 0.0, 0.14, 7.5, fill=ACCENT, rounded=False)
tb(s, 0.9, 0.95, 11.6, 0.4, "通信 2024 级「嵌入式设计」课程项目  ·  题目 C", 14, False, MUTED)
tb(s, 0.9, 2.05, 11.6, 1.3, "城市小功率 FM 黑电台智能监测系统", 40, True, INK)
rect(s, 0.9, 3.42, 1.3, 0.09, fill=ACCENT, rounded=False)
tb(s, 0.9, 3.75, 11.6, 0.5,
   "STM32F103C8T6 + TEA5767 + ESP8266-01S + 0.96 英寸 OLED  ｜  FreeRTOS 多任务",
   16, False, TEXT)
tb(s, 0.9, 4.75, 11.6, 0.9,
   "全频段 206 点自动扫描      ·      建库白名单      ·      连中 3 轮确认告警\n"
   "本地 Flash 数据库      ·      PC 上位机瀑布图 / 频谱曲线 / 告警列表", 15, False, MUTED, ls=1.35)
tb(s, 0.9, 6.45, 11.6, 0.4,
   "汇报人：组长      ｜      2026 年 12 月      ｜      github.com/wangxiboy/FM__Monitor",
   11, False, FAINT)

# ================================================================ 02 团队分工
s = add_slide()
header(s, "团队分工", "组长 王思博 · 成员 李硕 · 成员 廖锡")
team = [
    ("王思博", "组长 · 总体架构 / 固件核心 / 答辩主讲",
     ["总体方案与架构：四层结构、FreeRTOS 六任务",
      "固件核心：扫描 / 判定 / 告警状态机 / 建库 / 调度",
      "串口命令行、文本报告、联调与问题定位",
      "GitHub 维护、演示脚本、答辩主讲"],
     "交付：固件核心代码 · 演示脚本 · 答辩主讲"),
    ("李硕", "成员 · 硬件与底层驱动",
     ["硬件选型与接线（STM32 / TEA5767 / OLED / ESP-01S）",
      "接线图 Docs/wiring.png 整理与维护",
      "底层驱动：TEA5767 / OLED / 按键 / Flash（白名单 A/B、日志环）",
      "硬件调试：OLED 时序、I²C 接触、天线"],
     "交付：驱动代码 · 接线图 · 硬件章节报告"),
    ("廖锡", "成员 · 通信与上位机",
     ["ESP8266 驱动与 AT 状态机（连接 / 重连 / 收发）",
      "网络层：TCP 帧协议 HB/SPEC/EVT/TXT、上报与命令、断网缓存",
      "PC 上位机：ui.py 瀑布图/频谱曲线/告警列表、server.py、proto.py",
      "上下位机联调、网络配置"],
     "交付：网络层与上位机代码 · 通信章节报告"),
]
for i, (name, role, bullets, deliver) in enumerate(team):
    cx = 0.6 + i * 4.13
    rect(s, cx, 1.5, 3.9, 4.85, fill=PANEL)
    rect(s, cx, 1.5, 3.9, 0.08, fill=ACCENT, rounded=False)
    tb(s, cx + 0.25, 1.72, 3.4, 0.5, name, 22, True, INK)
    tb(s, cx + 0.25, 2.22, 3.45, 0.3, role, 10.5, True, ACCENT)
    tb(s, cx + 0.25, 2.72, 3.45, 2.7, "\n".join("· " + b for b in bullets), 9.8,
       False, TEXT, ls=1.3)
    tb(s, cx + 0.25, 5.62, 3.45, 0.5, deliver, 9.2, False, MUTED, ls=1.2)
tb(s, 0.6, 6.55, 12.1, 0.4,
   "共同：每人一份大作业报告（9 章模板，各自章节详写）· 阶段汇报与最终汇报 PPT 共同审阅 · 演示排练与现场答辩",
   10, False, MUTED)

# ================================================================ 02 成果一页看懂
s = add_slide()
header(s, "成果速览：一页看懂", "任务书 4 项要求全部落地，并加了 OLED / 按键 / 听台等本地交互", 2)
tiles = [
    ("206", "点 / 轮", "全频段 87.5~108.0 MHz，0.1 MHz 步进；单轮 4.5 s"),
    ("30", "秒 / 轮周期", "开机自动循环扫描；PERIOD 10~3600 s 可调"),
    ("6", "条白名单", "建库 5 个候选台 + 补录 87.6；Flash A/B 双页掉电保留"),
    ("3", "轮确认告警", "连中 3 轮 → ALARM；连失 5 轮 → CLOSED"),
]
for i, (num, unit, desc) in enumerate(tiles):
    x = 0.6 + i * 3.09
    rect(s, x, 1.55, 2.88, 2.35, fill=PANEL)
    tb(s, x + 0.28, 1.72, 2.4, 0.95, num, 46, True, ACCENT)
    tb(s, x + 0.30, 2.56, 2.3, 0.32, unit, 12.5, True, MUTED)
    tb(s, x + 0.28, 2.98, 2.36, 0.85, desc, 11, False, TEXT, ls=1.25)
tb(s, 0.6, 4.3, 12.1, 0.4, "系统链路", 13, True, INK)
rect(s, 0.6, 4.78, 12.1, 1.35, fill="F8FAFC", line="E2E8F0")
tb(s, 0.85, 4.95, 11.6, 1.05,
   "TEA5767 调谐/读数  →  SCAN 扫 206 点  →  双缓冲快照  →  JUDGE 建库/打分/状态机  →  "
   "ALARM 三路落地\n"
   "（Flash 日志环 384 条 · TCP EVT 帧 · 音频取证预留）  →  OLED 显示  +  NET 上传  →  PC 上位机",
   12.5, False, TEXT, ls=1.35)
tb(s, 0.6, 6.35, 12.1, 0.4,
   "附加：OLED 三页手动翻页（KEY1）· 按键立即扫描（KEY2）· TUNE 听台 · 串口命令行 20 条 · 双 I²C 物理隔离",
   11.5, False, MUTED)

# ================================================================ 03 任务书对照
s = add_slide()
header(s, "任务书 4 项要求 → 实现与验证", "每一项都有实测日志 / 上位机画面 / 落盘记录佐证", 3)
cols = [(0.6, 3.15), (3.95, 6.9), (11.05, 1.7)]
tb(s, cols[0][0], 1.42, cols[0][1], 0.3, "任务书要求", 11.5, True, MUTED)
tb(s, cols[1][0], 1.42, cols[1][1], 0.3, "我们的实现", 11.5, True, MUTED)
tb(s, cols[2][0], 1.42, cols[2][1], 0.3, "状态", 11.5, True, MUTED)
rect(s, 0.6, 1.75, 12.13, 0.02, fill="E2E8F0", rounded=False)
items = [
    ("① FM 收音 + 连续自动搜台，记录节目频道电平",
     "TEA5767 全频段 206 点；每点驻留 20 ms、读 3 次取中位；一轮 4.5 s，默认 30 s 周期\n"
     "电平落四处：OLED 频谱柱 / 上位机瀑布图+曲线 / 串口 DUMP CSV / 上位机 spectrum.csv"),
    ("② Flash 存合法频道 + 参数特征；发现可疑新频道或已知频道异常，记录本地数据库",
     "建库白名单（6 轮 60% 命中、独立峰）→ 六判据打分 → 3 轮确认 ALARM / 5 轮 CLOSED\n"
     "告警写 Flash 环形日志 384 条 + EVT 上传 + OLED 告警页 + PB5 灯"),
    ("③ ESP8266 WiFi + PC 模拟监测系统：通信 / 上传 / 接收命令",
     "ESP-AT 状态机（RESET→AT→JOIN→TCP→ONLINE→BACKOFF）；TCP 自定义帧 HB/SPEC/EVT/TXT\n"
     "PC 端 ui.py：瀑布图、频谱曲线、告警列表、状态、9 个控制按钮"),
    ("④ 使用 RTOS 实现多任务",
     "FreeRTOS V10.5.1：SCAN / JUDGE / NET / AUDIO / UI / MON 六任务\n"
     "独立看门狗 2 s、栈水位与堆余量每 30 s 上报、优先抢占+时间片"),
]
y = 1.90
for i, (req, impl) in enumerate(items):
    tb(s, 0.6, y + 0.08, 3.15, 1.0, req, 12.5, True, INK, ls=1.25)
    tb(s, 3.95, y + 0.08, 6.9, 1.0, impl, 11.2, False, TEXT, ls=1.25)
    tb(s, 11.05, y + 0.08, 1.7, 0.35, "✔ 已实现", 12, True, ACCENT)
    y += 1.13
    if i < 3:
        rect(s, 0.6, y - 0.10, 12.13, 0.015, fill="E2E8F0", rounded=False)
tb(s, 0.6, 6.55, 12.1, 0.4,
   "另有加分项：OLED 三页显示 · 按键（KEY1 翻页 / KEY2 立即扫描）· TUNE 听台 · 串口命令行 20 条 · 时间对时",
   11, False, MUTED)

# ================================================================ 04 系统总体架构
s = add_slide()
header(s, "系统总体架构", "采集 → 判定 → 上报 → 显示；本地 Flash 保证脱网可用、掉电不丢", 4)
# 左：TEA5767
b = rect(s, 0.55, 1.85, 2.35, 1.65, fill=PANEL2, line="BAE6FD")
box_text(b, "TEA5767\nFM 调谐 + 4 位场强\nI²C1 · 0x60 · PB6/PB7", 11.5)
# 中：STM32 主框
b = rect(s, 3.25, 1.45, 4.7, 4.1, fill="F8FAFC", line="CBD5E1")
tb(s, 3.45, 1.52, 4.3, 0.35, "STM32F103C8T6 · FreeRTOS", 12.5, True, INK)
tasks = [("SCAN", "全频段扫描"), ("JUDGE", "判定/建库/告警"),
         ("NET", "ESP AT + 上报"), ("UI", "OLED/按键/串口"),
         ("AUDIO", "取证(预留)"), ("MON", "看门狗/统计")]
for i, (name, desc) in enumerate(tasks):
    cx = 3.45 + (i % 3) * 1.52
    cy = 2.05 + (i // 3) * 1.55
    rect(s, cx, cy, 1.42, 1.32, fill=WHITE, line="CBD5E1")
    tb(s, cx + 0.08, cy + 0.16, 1.26, 0.3, name, 12.5, True, ACCENT, align=PP_ALIGN.CENTER)
    tb(s, cx + 0.06, cy + 0.58, 1.30, 0.6, desc, 9.5, False, MUTED, align=PP_ALIGN.CENTER)
# 串口
b = rect(s, 3.25, 5.75, 4.7, 0.72, fill=PANEL)
box_text(b, "USART1 · 115200 · 串口命令行 / 运行日志（PA9/PA10）", 10.5)
# 右：ESP → PC
b = rect(s, 8.35, 1.45, 2.15, 1.05, fill=PANEL2, line="BAE6FD")
box_text(b, "ESP-01S\nUSART2 115200", 11)
b = rect(s, 10.9, 1.45, 1.83, 1.05, fill=PANEL2, line="BAE6FD")
box_text(b, "PC 上位机\nui.py (8080)", 11)
tb(s, 8.42, 2.55, 4.2, 0.3, "TCP 帧：HB / SPEC / EVT / TXT  ＋  下行命令", 10, False, MUTED)
# 右：OLED / 按键 / LED
b = rect(s, 8.35, 3.1, 2.15, 0.9, fill=PANEL2, line="BAE6FD")
box_text(b, "OLED 128×64\n三页显示", 10.5)
b = rect(s, 8.35, 4.15, 2.15, 0.9, fill=PANEL2, line="BAE6FD")
box_text(b, "按键 KEY1/KEY2\nPB0/PB1", 10.5)
b = rect(s, 10.9, 3.1, 1.83, 1.95, fill=PANEL2, line="BAE6FD")
box_text(b, "LED / 指示灯\n\nPB5 告警灯\nPC13 心跳灯", 10.5)
# Flash
b = rect(s, 8.35, 5.45, 4.38, 0.95, fill=PANEL)
box_text(b, "内部 Flash：白名单 A/B 双页（含模式/网络配置）+ 告警日志环 6 页 × 64 条\n掉电不丢 · CRC 校验", 10)
# 箭头
arrow(s, 2.92, 2.65, 3.23, 2.65)
arrow(s, 7.98, 1.95, 8.33, 1.95)
arrow(s, 10.52, 1.95, 10.88, 1.95)
arrow(s, 7.98, 3.55, 8.33, 3.55)
arrow(s, 7.98, 4.6, 8.33, 4.6)
arrow(s, 7.98, 6.05, 8.33, 6.05, color="94A3B8")
tb(s, 0.55, 4.05, 2.4, 1.2, "2.4G WiFi\n手机热点 FMMon", 10.5, False, MUTED)
tb(s, 0.55, 6.65, 6.0, 0.3, "噪声底 → 判据打分 → 状态机 → 三路落地（本地库 / 网络 / 取证）", 10.5, False, MUTED)

# ================================================================ 05 硬件与接线
s = add_slide()
header(s, "硬件组成与接线", "5 个模块 + 按键 / LED；TEA5767 与 OLED 分两条 I²C，互不拖累", 5)
s.shapes.add_picture(ASSET_WIRING, Inches(0.55), Inches(1.35), width=Inches(7.75))
tb(s, 0.6, 6.55, 7.7, 0.3, "接线图：Docs/wiring.png（引脚与模块一一对应）", 10, False, FAINT)
x = 8.55
tb(s, x, 1.38, 4.3, 0.3, "关键引脚", 12, True, MUTED)
lines = [
    ("主控", "STM32F103C8T6 · 72 MHz · 64 KB Flash / 20 KB RAM"),
    ("收音", "TEA5767：PB6(SCL) / PB7(SDA)，硬件 I²C1，0x60"),
    ("WiFi", "ESP-01S：PA2→RX / PA3←TX，USART2 115200"),
    ("显示", "OLED：PB8(SCL) / PB9(SDA)，软件 I²C，0x3C"),
    ("人机", "KEY1 PB0 · KEY2 PB1（内部上拉）；LED PB5 告警 / PC13 心跳"),
    ("调试", "USART1：PA9 / PA10，115200 8N1"),
]
yy = 1.80
for k, v in lines:
    tb(s, x, yy, 0.62, 0.32, k, 10.5, True, ACCENT)
    tb(s, x + 0.66, yy, 3.95, 0.55, v, 10.5, False, TEXT, ls=1.18)
    yy += 0.62
rect(s, x, 5.55, 4.45, 1.1, fill=PANEL)
tb(s, x + 0.18, 5.68, 4.1, 0.85,
   "两个硬件要点：ESP 独立 3.3 V + 470 µF（峰值 300 mA）；FM 天线 ≈ 75 cm（1/4 波长）",
   10.5, False, TEXT, ls=1.3)

# ================================================================ 06 软件分层与任务
s = add_slide()
header(s, "软件分层与 FreeRTOS 任务", "四层单向依赖；MID 不碰硬件、BSP 不做业务判断（scripts 自动检查）", 6)
layers = [
    ("APP", "app_tasks / app_console / app_report", "只做调度：任务编排、命令分发、文本报告", "0E7490"),
    ("MID", "scan · judge · alarm · wl_build · station_db · log_ring · time · net_at", "算法与业务：扫描、判定、白名单、状态机、日志环", "0891B2"),
    ("BSP", "tea5767 · oled · esp8266 · flash · key · audio", "器件驱动：I²C/AT/Flash/软 I²C/ADC", "0E7490"),
    ("PORT", "hw_port_stm32f1 · os_port(freertos) · log", "寄存器级、FreeRTOS 封装、日志", "64748B"),
]
yy = 1.50
for code, mods, duty, col in layers:
    rect(s, 0.6, yy, 6.1, 0.95, fill="F8FAFC", line="E2E8F0")
    tb(s, 0.82, yy + 0.14, 0.85, 0.32, code, 13, True, col)
    tb(s, 1.65, yy + 0.12, 4.95, 0.30, mods, 8.6, False, INK, font=MONO)
    tb(s, 1.65, yy + 0.50, 4.95, 0.30, duty, 9.8, False, MUTED)
    yy += 1.06
tb(s, 0.6, 5.95, 6.1, 0.9,
   "分层检查：python Docs/check_layers.py 全部通过\n"
   "自检：python Docs/verify_all.py —— 58 项全部通过（0 失败）", 10.5, False, MUTED, ls=1.3)
# 右任务表
x = 7.0
tb(s, x, 1.38, 6.0, 0.3, "任务        优先级   栈(字)   职责", 10.5, True, MUTED, font=FONT)
tasks = [("SCAN", "4", "208", "全频段扫描 + 双缓冲快照"),
         ("JUDGE", "3", "320", "建库 / 打分 / 告警状态机"),
         ("NET", "2", "352", "ESP AT 状态机 + 上报/收命令"),
         ("AUDIO", "2", "208", "音频取证（当前关闭，预留）"),
         ("UI", "1", "320", "OLED / 按键 / 串口命令行"),
         ("MON", "1", "224", "喂狗、心跳、栈堆统计")]
yy = 1.78
rect(s, x, yy - 0.06, 5.75, 0.02, fill="E2E8F0", rounded=False)
for i, (t, p, st, d) in enumerate(tasks):
    tb(s, x, yy, 0.85, 0.3, t, 11, True, INK, font=MONO)
    tb(s, x + 0.85, yy, 0.45, 0.3, p, 11, False, TEXT)
    tb(s, x + 1.35, yy, 0.55, 0.3, st, 11, False, TEXT)
    tb(s, x + 1.98, yy, 3.85, 0.55, d, 10.2, False, TEXT, ls=1.15)
    yy += 0.66
tb(s, x, 5.95, 5.8, 0.95,
   "heap_4，configTOTAL_HEAP_SIZE = 9728 B；tick 1000 Hz\n"
   "实测栈剩余：SCAN 69 / JUDGE 224 / NET 71 / UI 181 words；堆余 ~200 B",
   10.2, False, MUTED, ls=1.3)

# ================================================================ 07 功能1 实现
s = add_slide()
header(s, "功能 1：全频段自动搜台 + 记录电平（实现）", "TEA5767 → 206 点 / 4.5 s；默认每 30 s 自动扫一轮，开机立即扫", 7)
steps = [
    ("1", "调谐", "87.5 → 108.0 MHz，0.1 MHz 步进 206 点；PLL = (f_kHz+225)×1000/8192，高本振 HLSI。"),
    ("2", "读数", "写 5 字节控制字 → 等 AGC 稳定 20 ms → 读场强 3 次取中位数（0~15 级）。"),
    ("3", "噪声底", "206 点电平取 30% 分位（不用均值，防强台把底噪拉偏）。"),
    ("4", "双缓冲", "s_buf[2] 轮流写；读方只读“上一块”，快照在临界区拷贝。"),
    ("5", "自动循环", "SCAN 任务：等 EVT_SCAN_REQ 或 30 s 超时 → 扫描 → 发布快照。"),
]
yy = 1.48
for num, name, desc in steps:
    tb(s, 0.62, yy, 0.5, 0.5, num, 20, True, ACCENT)
    tb(s, 1.15, yy + 0.02, 1.25, 0.35, name, 13, True, INK)
    tb(s, 2.42, yy + 0.03, 6.9, 0.75, desc, 11.5, False, TEXT, ls=1.25)
    yy += 0.95
rect(s, 0.6, 6.25, 8.9, 0.5, fill=PANEL)
tb(s, 0.78, 6.33, 8.6, 0.35,
   "单轮实测 4531 ms ≈ 206×(20 ms + I²C)　｜　PERIOD 10~3600 s 可调（默认 30 s）", 10.5, False, TEXT)
# 右侧数字
nums = [("206", "频点 / 轮"), ("0.1", "MHz 步进"), ("4.5", "s / 轮"), ("30", "s 默认周期")]
for i, (v, l) in enumerate(nums):
    bx = 9.85 + (i % 2) * 1.55
    by = 1.5 + (i // 2) * 1.55
    rect(s, bx, by, 1.45, 1.35, fill=PANEL)
    tb(s, bx, by + 0.18, 1.45, 0.6, v, 30, True, ACCENT, align=PP_ALIGN.CENTER)
    tb(s, bx, by + 0.85, 1.45, 0.3, l, 9.2, False, MUTED, align=PP_ALIGN.CENTER)

# ================================================================ 08 功能1 展示
s = add_slide()
header(s, "功能 1：结果展示", "同一份 206 点数据，三种看法：OLED 柱状图、上位机瀑布图 / 曲线、CSV 记录", 8)
s.shapes.add_picture(ASSET_CURVE, Inches(0.55), Inches(1.42), width=Inches(7.9))
# OLED 照片
s.shapes.add_picture(ASSET_OLED, Inches(8.7), Inches(1.42), width=Inches(2.15))
tb(s, 8.68, 4.45, 3.9, 0.3, "OLED 第 2/3 页（实测照片）", 10.5, True, MUTED)
pts = [
    "OLED 2/3 页：206 根柱 + 扫描进度竖线 + 标题 #轮数",
    "上位机瀑布图：每轮一行，5 条亮带、噪声底 5 级，鼠标悬停读频点/电平",
    "上位机「最新频谱曲线」：带坐标轴 + 峰频率标注",
    "串口 DUMP → 206 行 CSV；spectrum.csv 已累计 634 轮（12-21 ~ 12-26）",
]
yy = 4.75
for t in pts:
    tb(s, 8.68, yy, 4.05, 0.5, "· " + t, 10.2, False, TEXT, ls=1.2)
    yy += 0.52
tb(s, 0.6, 5.35, 7.9, 0.9,
   "实测：5 个台 87.7 / 93.4 / 95.1 / 95.6 / 96.3 MHz，场强 10~15 级，噪声底 5 级\n"
   "上位机 ui.py：瀑布图 + 最新频谱曲线 + 告警列表 + 节点状态（tkinter，无第三方依赖）",
   10.5, False, MUTED, ls=1.3)

# ================================================================ 09 功能2 建库
s = add_slide()
header(s, "功能 2：从扫描到白名单（建库）", "BUILD → ≥6 轮统计 → 候选表 → COMMIT → 存 Flash A/B 双页", 9)
flow = ["BUILD\n清统计·关告警", "≥6 轮\n每轮 206 点", "统计\nhits/lv/day/night", "独立峰\nCAND", "COMMIT 60\n→ MONITOR"]
for i, t in enumerate(flow):
    bx = 0.6 + i * 2.5
    rect(s, bx, 1.55, 2.25, 0.95, fill=PANEL, line="E2E8F0")
    box_text(s.shapes[-1], t, 10.5)
    if i < 4:
        arrow(s, bx + 2.28, 2.02, bx + 2.47, 2.02, color="94A3B8")
rules = [
    "候选门槛：hits ≥ 60% 轮次（6 轮→≥3）· 电平 > 噪声底+4 · 独立峰（平顶取最右）· ±100 kHz 邻频容差",
    "白名单条目 = 频率 + lv_min..lv_max + 立体声标志 + 允许时段(默认 00-00 全天) + 台名 AUTO",
    "写 Flash A/B 双页（带 seq + CRC16）；开机读回：db: 6 entries, page=A ... flags=0x0001",
    "建库期不告警（BUILD）；提交成功自动切 MONITOR 并写 flags=0x0001",
]
yy = 2.85
for r in rules:
    tb(s, 0.65, yy, 7.2, 0.8, "· " + r, 11, False, TEXT, ls=1.25)
    yy += 0.82
code_block(s, 0.6, 6.05, 12.1, 0.9,
           "候选表示例： idx 0: 87.7 lv 10..13  |  idx 1: 93.4 lv 11..13  |  idx 2: 95.1 lv 11..13  |  idx 3: 95.6 lv 10..11  |  idx 4: 96.3 lv 10..13\n"
           "白名单实测 6 条：87.7(10..13) · 93.4(11..13) · 95.1(11..13) · 95.6(10..11) · 96.3(10..13) · 87.6(10..12)", 10.5)
tb(s, 8.4, 2.85, 4.3, 1.2, "为什么是 6 轮 / 60%？\n抗偶发干扰（噪声尖峰/邻频裙边只出现 1~2 次就被刷掉），\n同时容忍真台偶尔漏一轮；6 是经验值，可改。", 10.5, False, MUTED, ls=1.3)

# ================================================================ 10 建库与白名单实况（截图）
s = add_slide()
header(s, "建库过程与白名单实况（实测截图）", "BUILD 19 轮 → 5 个候选 → COMMIT 60 → 白名单 6 条（含平顶相邻 87.6/87.7）", 10)
s.shapes.add_picture(ASSET_UI_BUILD, Inches(0.55), Inches(1.42), width=Inches(5.55))
tb(s, 0.58, 5.42, 5.6, 0.3, "ui.py（BUILD 模式）：19 轮、候选 5、判定门限 4 / 连中轮数 3", 9.2, False, FAINT)
s.shapes.add_picture(ASSET_WL, Inches(6.4), Inches(1.42), width=Inches(6.35))
tb(s, 6.4, 3.72, 6.35, 0.3, "白名单（WL 回复）：6 条 → 频率 · lv 区间 · 时段 · 台名", 9.2, False, FAINT)
tb(s, 6.42, 4.12, 6.3, 2.6,
   "· 字段：freq / lv(最低..最高) / win(时段) / AUTO（台名）\n"
   "· 87.7 / 93.4 / 95.1 / 95.6 / 96.3 为实测 5 台；87.6 与 87.7 是同一平顶相邻条目\n"
   "· 候选门槛：hits ≥ 60% 轮次、> 底噪+4、独立峰、±100 kHz 邻频容差\n"
   "· COMMIT 后自动切 MONITOR 并写 Flash（flags=0x0001），掉电保留；\n"
   "  WL ADD / WL DEL / WSAVE / WLOAD / WLCLEAR 可管理白名单",
   10.2, False, TEXT, ls=1.35)
tb(s, 0.58, 5.85, 5.6, 1.1,
   "· BUILD 期间只统计候选、不告警（界面 mode=BUILD）\n"
   "· 建库完成 COMMIT 60 后进入 MONITOR，白名单 6 条、日志 10/378 条、网络 ONLINE\n"
   "· 上位机显示：模式 / 扫描周期 30 s / 门限 4 / 连中 3 轮 / 建库轮数 / 候选数",
   10, False, TEXT, ls=1.3)

# ================================================================ 10 功能2 判定
s = add_slide()
header(s, "功能 2：可疑信号判定（打分 + 状态机）", "每轮 206 点逐点打分；门限默认 4（THR 可调 1~15）", 11)
crit = [
    ("不在白名单（>底噪+4 且独立峰）", "+4", "0x01"),
    ("能量峰偏离 100 kHz 栅格（25 kHz 复扫 ±100 kHz）", "+2", "0x02"),
    ("夜间 00:00~05:00 出现", "+1", "0x04"),
    ("白名单台场强 > 上限+4（突变）", "+2", "0x08"),
    ("白名单台在允许时段外仍在播（冒用）", "+4", "0x04"),
    ("连中多轮（hit≥3）", "+2", "0x20"),
    ("IF 频偏指纹（预留，未启用）", "+2", "0x10"),
]
tb(s, 0.6, 1.38, 6.3, 0.3, "判据（reason 位图）", 11, True, MUTED)
tb(s, 6.05, 1.38, 0.8, 0.3, "分值", 11, True, MUTED)
tb(s, 6.9, 1.38, 0.9, 0.3, "bit", 11, True, MUTED)
yy = 1.78
for c, sc, bit in crit:
    tb(s, 0.62, yy, 5.35, 0.55, c, 10.5, False, TEXT, ls=1.15)
    tb(s, 6.05, yy, 0.8, 0.3, sc, 12.5, True, ACCENT)
    tb(s, 6.9, yy, 0.9, 0.3, bit, 10, False, MUTED, font=MONO)
    rect(s, 0.6, yy + 0.52, 7.1, 0.01, fill="E2E8F0", rounded=False)
    yy += 0.62
tb(s, 0.62, 6.25, 7.2, 0.5,
   "防误报四件套：独立峰 · ±100 kHz 邻频容差 · 多轮确认 · 噪声底 30% 分位", 10.5, False, MUTED)
# 状态机（蛇形：上一行左→右，下一行右→左）
lx, rx = 7.95, 10.35
ry1, ry2 = 1.85, 3.45
for (nm, d, bg, bx, by) in [
        ("IDLE", "正常 · hit=0", "F8FAFC", lx, ry1),
        ("SUSPECT", "可疑观察 · hit=1", PANEL2, rx, ry1),
        ("ALARM", "告警 · hit=3", "FEE2E2", rx, ry2),
        ("CLOSED", "归档（已上报收尾）", PANEL, lx, ry2)]:
    b = rect(s, bx, by, 2.15, 1.0, fill=bg, line="CBD5E1")
    box_text(b, nm + "\n" + d, 10.5, nm == "ALARM", INK)
arrow(s, lx + 2.18, ry1 + 0.50, rx - 0.03, ry1 + 0.50)
arrow(s, rx + 1.07, ry1 + 1.02, rx + 1.07, ry2 - 0.02)
arrow(s, rx - 0.03, ry2 + 0.50, lx + 2.18, ry2 + 0.50)
tb(s, 7.95, 4.9, 4.85, 1.5,
   "转移条件：IDLE —分数≥门限(4)→ SUSPECT —连中3轮→ ALARM —连失5轮→ CLOSED\n"
   "SUSPECT 某轮分数 < 门限 → 回 IDLE；CLOSED 后再连中 3 轮 → 重新 ALARM\n"
   "连中轮数可用 HITS 1~9 改（演示可 HITS 1）", 9.8, False, MUTED, ls=1.35)

# ================================================================ 11 功能2 实证
s = add_slide()
header(s, "功能 2：告警实证（等价模拟 · 真实扫描数据）", "删掉白名单里一个台（只删 RAM）= 出现一个白名单外频点（96.3 或 93.4 实测）", 12)
code_block(s, 0.6, 1.5, 6.4, 2.6,
           "THR 4\nWL DEL 963\n...\nI/ALARM ALARM 96.4 MHz  level=13  score=4\n"
           "        reason=0x01  hit=3\nI/APP   alarm handled: ring=1 record(s), active=1\n...\n"
           "WLOAD\nI/ALARM 96.4 MHz closed (signal gone)", 11)
ev = [
    "串口：ALARM 96.4 MHz score=4 reason=0x01 hit=3；恢复后 closed",
    "上位机告警列表新增一行：96.4MHz lv11 score4 不在白名单 seq=1",
    "帧数 EVT +1、告警数 +1；恢复后回 0",
    "PB5 告警灯亮；CLOSED 后灭（f5524b3 起）",
    "OLED 自动跳到 3/3 告警页（freq/rssi/score/reason/seq）",
    "本地库 LOG 5：[0] 96.4 MHz lv=13 score=4 rsn=0x01 st=2 seq=1",
    "重启后 LOG 10 记录仍在（log ring: 10 records）",
]
yy = 4.3
for e in ev:
    tb(s, 0.65, yy, 6.4, 0.4, "✔ " + e, 10, False, TEXT)
    yy += 0.37
# 右侧：上位机实测截图（告警列表 + 频谱）
s.shapes.add_picture(ASSET_UI_ALARM, Inches(7.35), Inches(1.5), width=Inches(5.35))
tb(s, 7.35, 5.30, 5.4, 0.3,
   "ui.py 实测：告警列表 96.4MHz lv11 score 4 不在白名单 seq=1（MONITOR）",
   9.2, False, FAINT)
rect(s, 7.35, 5.68, 5.35, 1.22, fill="FFFBEB")
tb(s, 7.52, 5.76, 5.05, 1.08,
   "说明（如实）：96.4 / 96.3 是同一台的平坦峰，平顶取最右点，所以删掉 96.3 后独立峰判据报的是 96.4；\n"
   "真信号注入（车载 MP3 发射器 98.7 MHz）暂未实测，演示用等价模拟（数据为真实扫描）；\n"
   "状态机四态实测通过：IDLE→SUSPECT(hit1)→ALARM(hit3)→CLOSED(连失 5 轮)。",
   8.6, False, "78350F", ls=1.3)

# ================================================================ 13 告警现场实拍
s = add_slide()
header(s, "告警现场：OLED 告警页 + 告警灯（实拍）", "删 93.4 后连中 3 轮 → 屏幕自动跳到 3/3 告警页；红圈处为告警灯", 13)
s.shapes.add_picture(ASSET_OLED_ALARM, Inches(0.55), Inches(1.35), width=Inches(6.55))
tb(s, 0.58, 6.5, 6.6, 0.3, "现场照片：OLED 3/3 告警页 + 告警灯（PB5 亮）", 9.5, False, FAINT)
tx = 7.55
tb(s, tx, 1.42, 5.2, 0.35, "屏幕上的内容（逐项对照）", 12, True, MUTED)
rows = [
    ("LAST ALARM 3/3", "出现新告警 → 自动跳到第 3/3 告警页"),
    ("freq 93.4 MHz", "可疑频点（把 93.4 从白名单删掉后出现）"),
    ("rssi 13", "场强 13 级"),
    ("score 4", "风险分 4 ≥ 门限 4"),
    ("reason 0x01", "判据位 0x01 = 不在白名单"),
    ("seq 1   net:ONLINE", "告警序号；ESP 在线，EVT 已上报上位机"),
]
yy = 1.9
for k, v in rows:
    tb(s, tx, yy, 5.2, 0.3, k, 11, True, ACCENT, font=MONO)
    tb(s, tx, yy + 0.32, 5.2, 0.3, v, 9.6, False, TEXT)
    yy += 0.75
tb(s, tx, 6.45, 5.2, 0.5,
   "与上位机告警列表、串口 ALARM 行、Flash 日志记录为同一事件", 9.2, False, MUTED)

# ================================================================ 14 上位机告警列表实测
s = add_slide()
header(s, "上位机告警列表实测：告警 + 收尾", "两条 EVT：seq=1 不在白名单（ALARM）→ seq=2 连续多轮命中（收尾 CLOSED）", 14)
s.shapes.add_picture(ASSET_UI_ALARM2, Inches(0.55), Inches(1.42), width=Inches(6.25))
tb(s, 0.58, 5.92, 6.3, 0.3, "ui.py 运行截图：节点 1 · CRC 错 0 · 告警列表 2 条 · 本地日志 13/378", 9.2, False, FAINT)
tx = 7.05
bullets = [
    ("帧数 35", "SPEC 11 / EVT 2 / HB 5 / TXT 17；CRC 错 0；噪声底 5"),
    ("22:01:03  seq=1", "96.4MHz lv10 score4 不在白名单 → ALARM 事件"),
    ("22:01:57  seq=2", "96.4MHz lv10 score2 连续多轮命中 → 收尾（CLOSED）事件"),
    ("右栏解析", "MONITOR · wl 6 entries · period 30 s · last 4531 ms · threshold 4 · hits 3"),
    ("本地日志", "13/378 records（1 page）—— 告警/收尾都写 Flash 日志环"),
    ("网络", "ONLINE，tx 2 rx 3 err 3 reconn 2（期间重连过）"),
]
yy = 1.52
for k, v in bullets:
    tb(s, tx, yy, 5.6, 0.3, k, 11, True, ACCENT)
    tb(s, tx, yy + 0.32, 5.6, 0.35, v, 9.6, False, TEXT, ls=1.15)
    yy += 0.78
tb(s, tx, 6.35, 5.65, 0.7,
   "界面把判据位翻译成中文（0x01 不在白名单 / 0x20 连续多轮命中）；\n"
   "新版界面对每条记录也标出 ALARM / CLOSED 状态。", 9.2, False, MUTED, ls=1.25)

# ================================================================ 12 功能3 通信与上位机
s = add_slide()
header(s, "功能 3：ESP8266 联网 + PC 上位机", "AT 状态机 + TCP 自定义帧；上位机 tkinter 单文件，无第三方依赖", 15)
chain = ["RESET", "WAIT_AT", "JOIN", "TCP", "ONLINE", "BACKOFF"]
for i, c in enumerate(chain):
    bx = 0.6 + i * 1.07
    rect(s, bx, 1.42, 0.92, 0.5, fill=PANEL, line="CBD5E1")
    box_text(s.shapes[-1], c, 8.5)
tb(s, 0.6, 2.0, 6.6, 0.8,
   "ATE0 · CWMODE=1 · CIPMUX=0 → CWJAP(15s) → CIPSTART(8s)\n"
   "失败退避 2/4/8/16/32 s；在线 90 s 无数据自动重连",
   9.2, False, MUTED, ls=1.2)
tb(s, 0.6, 2.85, 6.6, 0.9,
   "帧格式：$FMM,<ver>,<devid>,<seq>,<ts>,<TYPE>,<payload>*<CRC16>\n"
   "TYPE：HB 心跳 30 s · SPEC 每轮 · EVT 告警 · TXT 文本回复\n"
   "下行命令：SCAN / REPORT / TIME / THR / PERIOD / BUILD / COMMIT / STATUS / CAND / LIST",
   9.2, False, INK, font=MONO, ls=1.3)
cmds = [
    "上位机界面：瀑布图（每轮一行）+ 最新频谱曲线 + 告警列表",
    "右栏：节点数 / 最后收包 / 帧数 / CRC 错 / 噪声底 / 告警数 / 最近频谱",
    "解析 STATUS 回复：模式 / 扫描 / 判定 / 日志 / 网络",
    "控制区：立即扫描 · 上报频谱 · 上报时间 · 看状态/候选表/白名单",
    "建库三个按钮带确认弹窗（防误触）；节点断线 90 s 自动清理",
]
yy = 4.05
for c in cmds:
    tb(s, 0.62, yy, 6.5, 0.45, "· " + c, 10, False, TEXT)
    yy += 0.46
s.shapes.add_picture(ASSET_UI_BUILD, Inches(7.3), Inches(1.42), width=Inches(5.45))
tb(s, 7.3, 5.32, 5.45, 0.3, "ui.py 运行截图：瀑布图（每轮一行）+ 最新频谱曲线 + 节点状态/控制区", 9.2, False, FAINT)

# ================================================================ 13 可靠性
s = add_slide()
header(s, "可靠性与工程细节", "64 KB Flash / 20 KB RAM 的 MCU 上跑 6 个任务 + 网络 + 显示：靠这些机制兜底", 16)
tiles2 = [
    ("看门狗 2 s", "独立 IWDG；MON 任务每 1 s 喂狗\n告警路径显式喂狗，防长操作复位"),
    ("双缓冲快照", "扫描写下一块，判定读上一块\n临界区只做拷贝，绝不 I/O"),
    ("Flash A/B + CRC", "白名单/网络配置双页轮流写\n回读校验失败保留旧页"),
    ("环形日志 384 条", "6 页 × 64 条；满了覆盖最旧\n串口 LOG/LOGCLR 可查看/清空"),
    ("断网缓存 24 条", "EVT 发送失败入缓存\n重连后补传（report cached+）"),
    ("自动重连/恢复", "ESP 退避重连；OLED 5 s 重试初始化\n按键/串口/网络命令三路同源"),
]
for i, (t, d) in enumerate(tiles2):
    bx = 0.6 + (i % 3) * 4.08
    by = 1.45 + (i // 3) * 1.85
    rect(s, bx, by, 3.9, 1.65, fill="F8FAFC", line="E2E8F0")
    tb(s, bx + 0.22, by + 0.16, 3.5, 0.4, t, 14, True, ACCENT)
    tb(s, bx + 0.22, by + 0.66, 3.5, 0.9, d, 10.5, False, TEXT, ls=1.3)
tb(s, 0.62, 5.45, 12.1, 1.1,
   "资源：Flash 45,804 B / 56 KB（79.9%）· RAM 20,432 B / 20 KB（99.8%）· FreeRTOS 堆 9,728 B（余 ~200 B）\n"
   "实测栈水位（words）：SCAN 69 · JUDGE 224 · NET 71 · UI 181；看门狗复位原因寄存器可查（0 = 正常）",
   11, False, TEXT, ls=1.35)
tb(s, 0.62, 6.45, 12.1, 0.4,
   "OLED 整屏限 500 ms 刷一次（软 I²C 1 KB ≈ 180 ms）→ 按键/串口轮询回到 ~200 ms 周期",
   10, False, MUTED)

# ================================================================ 14 工作量与验收
s = add_slide()
header(s, "工作量与验收数据", "能拿出来看的东西：代码、提交、自检、实测记录、现场演示", 17)
nums2 = [
    ("7.7k", "行自写固件（APP+MID+BSP+PORT）"),
    ("0.9k", "行 PC 上位机 Python"),
    ("45", "次 git 提交（20+ 次真实 bug 修复）"),
    ("58", "项自动自检（verify_all）全部通过"),
    ("634", "轮频谱记录（spectrum.csv）"),
    ("2206", "帧通信记录（frames.csv）"),
    ("10", "条告警记录掉电持久化实测"),
    ("0", "次看门狗复位（正常运行时）"),
]
for i, (v, l) in enumerate(nums2):
    bx = 0.6 + (i % 4) * 3.09
    by = 1.5 + (i // 4) * 1.55
    rect(s, bx, by, 2.88, 1.38, fill=PANEL)
    tb(s, bx + 0.2, by + 0.12, 2.5, 0.6, v, 30, True, ACCENT)
    tb(s, bx + 0.2, by + 0.82, 2.55, 0.5, l, 9.2, False, TEXT, ls=1.15)
tb(s, 0.62, 4.75, 12.1, 1.7,
   "几个真实的坑（都记在 git 提交里）：看门狗 2 s 复位（DMA1 时钟没开）· 任务栈溢出（日志栈 628→472 B）\n"
   "空白名单存不进网络配置（Flash 拒 0 长度写）· ESP 缺 CWMODE=1 / +IPD 解析 / SEND OK 同步\n"
   "判定：25 kHz 复扫放错位置、平顶被邻频否掉、UTC 当北京时间、EVT 与 AT 抢 UART → 静态待发队列",
   10.5, False, TEXT, ls=1.4)
tb(s, 0.62, 6.55, 12.1, 0.4,
   "代码与文档：README（接线/协议/命令/验收）· Docs/DEMO.md（演示脚本）· 工程说明 docx/pdf · 接线图 · 自检脚本",
   10, False, MUTED)

# ================================================================ 15 演示流程
s = add_slide()
header(s, "现场演示流程（10 分钟）", "先看正常监测，再制造一个“陌生频点”看告警，最后掉电验证 + 恢复", 18)
demo = [
    ("1", "上电自检", "串口：TEA5767 OK · db: 6 entries flags=0x0001 · online · time synced", "10 s"),
    ("2", "按键 + OLED", "KEY1 翻三页：1/3 状态 · 2/3 频谱柱状图 · 3/3 最近告警；KEY2 立即扫描", "1 min"),
    ("3", "上位机", "瀑布图 / 曲线；点 看状态 STATUS、看白名单、立即扫描", "1.5 min"),
    ("4", "告警演示", "WL DEL 963（不 WSAVE）→ 等 3 轮（或 HITS 1）→ ALARM 96.4 MHz", "1.7 min"),
    ("5", "掉电保持", "RESET → log ring: N records；上位机自动重连；白名单仍 5 条", "30 s"),
    ("6", "恢复", "WLOAD → 连失 5 轮 → closed；灯灭、告警数回 0", "2.5 min"),
    ("7", "听台（可选）", "TUNE 934 → LISTEN 93.4 MHz（耳机出声）→ TUNE 0 回扫描", "30 s"),
]
yy = 1.45
for num, nm, d, t in demo:
    tb(s, 0.62, yy, 0.4, 0.4, num, 16, True, ACCENT)
    tb(s, 1.05, yy + 0.02, 1.7, 0.35, nm, 12.5, True, INK)
    tb(s, 2.8, yy + 0.03, 7.9, 0.4, d, 10.5, False, TEXT)
    tb(s, 11.0, yy + 0.03, 1.3, 0.35, t, 10, False, MUTED, align=PP_ALIGN.RIGHT)
    yy += 0.70
tb(s, 0.62, 6.65, 12.1, 0.35,
   "应急：WLOAD 恢复白名单 · THR 4 · PERIOD 30 · 模式卡 BUILD 用 MONITOR（或等 6 轮 COMMIT 60）",
   9.8, False, MUTED)

# ================================================================ 16 结束
s = add_slide()
rect(s, 0.0, 0.0, 13.333, 0.14, fill=ACCENT, rounded=False)
tb(s, 0.9, 2.1, 11.6, 0.9, "谢谢！", 44, True, INK)
rect(s, 0.9, 3.15, 1.3, 0.09, fill=ACCENT, rounded=False)
tb(s, 0.9, 3.5, 11.6, 0.6, "城市小功率 FM 黑电台智能监测系统 —— 题目 C", 18, False, TEXT)
tb(s, 0.9, 4.55, 11.6, 1.6,
   "一句话：从“搜台”到“看见可疑频道”到“报警并留证据”，\n"
   "全链路在 STM32 上跑通，联网到 PC 上位机；数据可查、可导出、可复现。",
   14, False, MUTED, ls=1.4)
tb(s, 0.9, 6.45, 11.6, 0.4, "github.com/wangxiboy/FM__Monitor", 12, True, ACCENT)

OUT = os.path.join(ROOT, "Docs", "FM_Monitor_汇报.pptx")
prs.save(OUT)
print("saved", OUT, len(prs.slides.__iter__.__self__._sldIdLst))
