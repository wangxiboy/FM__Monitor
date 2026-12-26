# -*- coding: utf-8 -*-
"""
ui.py —— 上位机图形界面（tkinter，无第三方依赖）

用法：
    python ui.py                    # 监听 8080，连上节点就出图
    python ui.py --port 9000 --fake # 无硬件，自己造数据看效果

界面三块：
    上   瀑布图：横轴 87.5~108MHz，纵轴时间，颜色越亮场强越高
    下左 告警列表：时间/频点/场强/风险分/判据
    下右 控制按钮 + 状态
"""
from __future__ import annotations

import argparse
import collections
import threading
import time
import tkinter as tk
from tkinter import ttk

import proto
import server as srv

# 场强 0~15 映射到颜色（黑 -> 蓝 -> 青 -> 黄 -> 白）
PALETTE = [
    "#000000", "#000018", "#000030", "#000048", "#000060",
    "#002060", "#004060", "#006060", "#008060", "#00a060",
    "#20c040", "#60d020", "#a0e000", "#e0e000", "#ffff60", "#ffffff",
]

BG = "#101418"     # 全局背景色
ROWS = 110         # 瀑布图保留多少行（= 多少帧历史）
SCALE = 4          # 每个频点占几个像素


class App:
    def __init__(self, root: tk.Tk, store: srv.FrameStore, node: srv.NodeServer):
        self.root = root
        self.store = store
        self.node = node
        self.rows = collections.deque(maxlen=ROWS)
        self.last_spec_ts = None
        self._lines_shown = 0

        root.geometry("1250x850+40+30")
        root.title("FM 黑电台监测 —— 上位机")
        root.configure(bg="#101418")

        # ---- 布局：左列 = 瀑布图 + 刻度 + 告警列表 + 节点回传；右列 = 状态 + 按钮 ----
        # 全部用固定尺寸，不让 pack 自己算：上一版让 Frame 自动伸展，
        # 结果画布被居中浮起来、右栏被挤出窗外。
        IMG_W = 206 * SCALE

        outer = tk.Frame(root, bg=BG)
        outer.pack(fill="both", expand=True, padx=8, pady=8)

        col_left = tk.Frame(outer, bg=BG)
        col_left.pack(side="left", fill="y")

        tk.Label(col_left, text="频谱瀑布图：横轴 87.5~108 MHz（每格 0.1MHz），"
                                "每行 = 一轮扫描（约 30s）；越亮=场强越高，最新一行在最上面",
                 fg="#c0d0e0", bg=BG, anchor="w",
                 font=("Microsoft YaHei", 9, "bold")).pack(fill="x", pady=(0, 2))

        self.img = tk.PhotoImage(width=IMG_W, height=ROWS)
        self.img.put("#000000", to=(0, 0, IMG_W, ROWS))
        self.canvas = tk.Canvas(col_left, width=IMG_W, height=ROWS,
                                highlightthickness=0, bg="#000000")
        self.canvas.pack(anchor="nw")
        self.photo_item = self.canvas.create_image(0, 0, anchor="nw", image=self.img)
        self.canvas.bind("<Motion>", self.on_mouse)

        self.ruler = tk.Canvas(col_left, width=IMG_W, height=18, bg=BG,
                               highlightthickness=0)
        self.ruler.pack(anchor="nw")
        for f in range(88, 109, 2):
            x = (f * 10 - 875) * SCALE
            self.ruler.create_line(x, 0, x, 5, fill="#607080")
            self.ruler.create_text(x, 12, text="%d" % f, fill="#8090a0",
                                   font=("Consolas", 7))
        self.ruler.create_text(IMG_W - 4, 12, text="MHz", fill="#8090a0",
                               anchor="e", font=("Consolas", 7))

        # 颜色图例：0（暗）→ 15（亮）= TEA5767 的 4 位场强等级
        leg = tk.Frame(col_left, bg=BG)
        leg.pack(anchor="nw", pady=(2, 0))
        self.legend = tk.Canvas(leg, width=16 * 18, height=28, bg=BG,
                                highlightthickness=0)
        self.legend.pack(side="left")
        for i in range(16):
            self.legend.create_rectangle(i * 18, 0, i * 18 + 16, 12,
                                         fill=PALETTE[i], outline="#304050")
            if i % 2 == 0:
                self.legend.create_text(i * 18 + 8, 20, text="%d" % i,
                                        fill="#8090a0", font=("Consolas", 7))
        tk.Label(leg, text="  场强等级 0(黑)→15(白)，噪声底常见 5 级",
                 fg="#8090a0", bg=BG, anchor="w",
                 font=("Microsoft YaHei", 8)).pack(side="left")

        self.hover = tk.Label(col_left,
                              text="把鼠标移到瀑布图上：显示该频点的频率/该行电平",
                              fg="#8090a0", bg=BG, anchor="w",
                              font=("Consolas", 8))
        self.hover.pack(fill="x", pady=(2, 0))

        tk.Label(col_left, text="最新频谱曲线（横轴 87.5~108 MHz，纵轴场强 0~15 级；"
                                "黄点=高于噪声底+4的峰）",
                 fg="#c0d0e0", bg=BG, anchor="w",
                 font=("Microsoft YaHei", 9, "bold")).pack(fill="x", pady=(8, 2))
        PLOT_H = 130
        self.plot = tk.Canvas(col_left, width=IMG_W, height=PLOT_H,
                              bg="#0a0e12", highlightthickness=0)
        self.plot.pack(anchor="nw")
        self._last_spec = None

        tk.Label(col_left, text="告警列表（最新在上）", fg="#c0d0e0", bg=BG,
                 anchor="w", font=("Microsoft YaHei", 9, "bold")).pack(
                     fill="x", pady=(8, 2))
        self.alarm_box = tk.Text(col_left, height=8, width=100, bg="#0a0e12",
                                 fg="#d0e0f0", insertbackground="#d0e0f0",
                                 font=("Consolas", 9), relief="flat")
        self.alarm_box.pack(anchor="nw")

        tk.Label(col_left, text="节点回传（STATUS / CAND 的网络回复）",
                 fg="#c0d0e0", bg=BG, anchor="w",
                 font=("Microsoft YaHei", 9, "bold")).pack(fill="x", pady=(8, 2))
        self.node_box = tk.Text(col_left, height=7, width=100, bg="#0a0e12",
                                fg="#a8d8a8", insertbackground="#a8d8a8",
                                font=("Consolas", 9), relief="flat")
        self.node_box.pack(anchor="nw")

        col_right = tk.Frame(outer, bg=BG, width=360)
        col_right.pack(side="left", fill="y", padx=(10, 0))
        col_right.pack_propagate(False)

        tk.Label(col_right, text="节点状态", fg="#c0d0e0", bg=BG, anchor="w",
                 font=("Microsoft YaHei", 9, "bold")).pack(fill="x")
        self.status = tk.Label(col_right, text="等待节点接入...", fg="#80c0ff",
                               bg=BG, justify="left", anchor="nw",
                               wraplength=330,
                               font=("Consolas", 9))
        self.status.pack(fill="x", pady=(2, 6))

        def add_button(text, cb, bg, hint):
            tk.Button(col_right, text=text, command=cb, width=24,
                      bg=bg, fg="#d0e0f0", relief="flat", anchor="w").pack(
                          fill="x", pady=(2, 0))
            tk.Label(col_right, text=hint, fg="#708090", bg=BG, anchor="w",
                     justify="left", font=("Microsoft YaHei", 7)).pack(fill="x")

        tk.Label(col_right, text="控制", fg="#c0d0e0", bg=BG, anchor="w",
                 font=("Microsoft YaHei", 9, "bold")).pack(fill="x", pady=(0, 2))
        add_button("立即扫描", lambda: self.send("SCAN"), "#203040",
                   "扫一轮（约 4.5 秒）")
        add_button("上报频谱", lambda: self.send("REPORT"), "#203040",
                   "立刻回传频谱")
        add_button("上报时间", lambda: self.send("TIME", int(time.time())), "#203040",
                   "下发 PC 时间对时")

        tk.Label(col_right, text="查询", fg="#c0d0e0", bg=BG, anchor="w",
                 font=("Microsoft YaHei", 9, "bold")).pack(fill="x", pady=(8, 2))
        add_button("看状态 STATUS", lambda: self.send("STATUS"), "#203040",
                   "节点状态报告")
        add_button("看候选表 CAND", lambda: self.send("CAND"), "#203040",
                   "建库候选（仅 BUILD 模式）")
        add_button("看白名单", lambda: self.send("LIST"), "#203040",
                   "Flash 里的合法频道")

        tk.Label(col_right, text="建库（谨慎）", fg="#c0d0e0", bg=BG,
                 anchor="w", font=("Microsoft YaHei", 9, "bold")).pack(
                     fill="x", pady=(8, 2))
        add_button("① 进入建库期", self.cb_build, "#2a4a2a",
                   "清统计、暂停告警")
        add_button("② 提交白名单", self.cb_commit, "#4a3a1a",
                   "候选写入 Flash")
        add_button("清空白名单", self.cb_wlclear, "#4a2020",
                   "⚠ 清空并写 Flash")

        self._seen_nodes = 0
        self.root.after(200, self.tick)

    # ---------------------------------------------------------- 下发命令
    def send(self, verb, *args):
        """所有按钮都走这里：没节点连接时明确提示，而不是静默失败。"""
        n = self.node.send_cmd(verb, *args)
        stamp = time.strftime("%H:%M:%S")
        if n == 0:
            self.node_box.insert(
                "end", "%s  [未发出] 没有节点连接，检查 ESP8266 是否在线/配网\n" % stamp)
        else:
            self.node_box.insert("end", "%s  [已下发] %s -> %d 个节点\n" % (
                stamp, verb, n))
        self.node_box.see("end")
        return n

    # ---------------------------------------------------------- 交互确认
    def _ask(self, title, msg, verb, *args):
        from tkinter import messagebox
        if messagebox.askyesno(title, msg):
            self.send(verb, *args)

    def cb_build(self):
        self._ask("进入建库期", "会清零建库统计并暂停告警，继续？", "BUILD")

    def cb_commit(self):
        self._ask("提交白名单", "把候选写入白名单并保存到 Flash，继续？", "COMMIT", 60)

    def cb_wlclear(self):
        self._ask("清空白名单", "清空白名单并写进 Flash（掉电保留），确定？", "WLCLEAR")

    # ---------------------------------------------------------- 定时刷新
    def tick(self):
        n = self.node.client_count()
        if n > 0 and self._seen_nodes == 0:
            self.send("STATUS")       # 节点刚接上就自动要一次状态，右栏马上有内容
        self._seen_nodes = n
        self.pull_spectrum()
        self.pull_alarms()
        self.pull_lines()
        self.pull_status()
        self.root.after(400, self.tick)

    @staticmethod
    def _expand(vals):
        """把抽稀过的点（n=103）按比例重采样成 206 个。"""
        n = len(vals)
        if n == 0:
            return []
        if n == 206:
            return [int(v) for v in vals]
        return [int(vals[min(n - 1, (i * n) // 206)]) for i in range(206)]

    def push_row(self, vals):
        """把 n 个点铺满 206 个格子。

        固件为了控制帧长会抽稀（FM_POINTS=206 时每 2 点取 1，n=103），
        所以这里必须按比例重采样，不能简单补零——否则半个屏幕全黑。
        """
        row = self._expand(vals)
        if not row:
            return
        self.rows.append(row)

        # 逐行重画：把旧的往下挤一行，最新一行放顶部
        # Tk 的 PhotoImage.put 两个硬要求（都是实测踩到的坑）：
        #   1. 颜色之间必须用空格分隔，否则报 can't parse color "#000048#000048..."
        #   2. 放大的做法是把同一个颜色**重复成多个 token**，
        #      而不是把颜色字符串 `*SCALE`（那样会拼成一个非法颜色名）
        for r, data in enumerate(reversed(self.rows)):
            if r >= ROWS:
                break
            tokens = []
            for v in data:
                tokens.extend([PALETTE[min(15, int(v))]] * SCALE)
            self.img.put("{" + " ".join(tokens) + "}",
                         to=(0, r, 206 * SCALE, r + 1))

    def pull_spectrum(self):
        st, spec, _ = self.store.snapshot()
        if spec and spec["ts"] != self.last_spec_ts:
            self.last_spec_ts = spec["ts"]
            self._last_spec = spec
            self.push_row(spec["vals"])
            self.redraw_plot()

    def redraw_plot(self):
        """最新一轮频谱的折线图：带频率轴/电平轴，并标出高于底噪+4的峰。"""
        c = self.plot
        c.delete("all")
        w = int(c.cget("width"))
        h = int(c.cget("height"))
        x0, x1 = 34, w - 8
        y0, y1 = 8, h - 18
        for lv in (0, 5, 10, 15):
            y = y1 - (y1 - y0) * lv / 15.0
            c.create_line(x0, y, x1, y, fill="#1c2833")
            c.create_text(x0 - 4, y, text="%d" % lv, fill="#8090a0",
                          anchor="e", font=("Consolas", 7))
        for f in range(88, 109, 2):
            x = x0 + (x1 - x0) * (f * 10 - 875) / 205.0
            c.create_line(x, y0, x, y1, fill="#16202a")
            c.create_text(x, y1 + 8, text="%d" % f, fill="#8090a0",
                          font=("Consolas", 7))
        c.create_text(x1, y1 + 8, text="MHz", fill="#8090a0", anchor="e",
                      font=("Consolas", 7))
        spec = self._last_spec
        if not spec:
            return
        vals = self._expand(spec.get("vals", []))
        if len(vals) < 2:
            return
        floor = int(spec.get("floor", 0))
        pts = []
        for i, v in enumerate(vals):
            x = x0 + (x1 - x0) * i / 205.0
            y = y1 - (y1 - y0) * max(0, min(15, v)) / 15.0
            pts.extend((x, y))
        c.create_line(*pts, fill="#40d0ff", width=1)
        for i, v in enumerate(vals):
            if v <= floor + 4:
                continue
            if i > 0 and v < vals[i - 1]:
                continue
            if i < 205 and v <= vals[i + 1]:
                continue
            x = x0 + (x1 - x0) * i / 205.0
            y = y1 - (y1 - y0) * max(0, min(15, v)) / 15.0
            c.create_oval(x - 3, y - 3, x + 3, y + 3, outline="#ffcc00",
                          fill="#ffcc00")
            c.create_text(x, max(y0 + 4, y - 10),
                          text="%.1f" % (87.5 + i * 0.1),
                          fill="#ffcc00", font=("Consolas", 7))

    def on_mouse(self, ev):
        """鼠标在瀑布图上移动 → 显示该列的频率和那一行的电平。"""
        col = ev.x // SCALE
        if col < 0 or col >= 206:
            return
        f = 87.5 + col * 0.1
        row = ev.y
        val = None
        if 0 <= row < len(self.rows):
            data = list(self.rows)[-1 - row]
            if col < len(data):
                val = data[col]
        self.canvas.delete("cursor")
        self.canvas.create_line(col * SCALE, 0, col * SCALE, ROWS,
                                fill="#ffffff", width=1, dash=(2, 2),
                                tags="cursor")
        if val is None:
            self.hover.config(text="%.1f MHz  （该行暂无数据）" % f)
        else:
            self.hover.config(text="%.1f MHz  电平 %d 级  %s" % (
                f, int(val), "最新一行" if row == 0 else "%d 行之前" % row))

    def pull_alarms(self):
        _, _, alarms = self.store.snapshot()
        if not alarms:
            return
        self.alarm_box.delete("1.0", "end")
        st_name = {1: "SUSPECT", 2: "ALARM", 3: "CLOSED"}
        for a in reversed(alarms[-40:]):
            st = st_name.get(a.get("state", 0), "")
            self.alarm_box.insert(
                "end",
                "%s  %5.1fMHz  lv%2d  score%2d  %-7s %s  seq=%d\n" % (
                    time.strftime("%H:%M:%S", time.localtime(a["when"])),
                    a["freq"] / 10.0, a["rssi"], a["score"], st,
                    a["why"], a["seq"]))

    def pull_lines(self):
        """把节点回传的 TXT 行显示出来（STATUS / CAND / LIST 的回复）。"""
        lines = self.store.lines_snapshot()
        if len(lines) == self._lines_shown:
            return
        self._lines_shown = len(lines)
        self.node_box.delete("1.0", "end")
        for when, text in lines[-60:]:
            self.node_box.insert("end", "%s  %s\n" % (
                time.strftime("%H:%M:%S", time.localtime(when)), text))
        self.node_box.see("end")

    @staticmethod
    def _last_status(lines):
        """从节点回传的 TXT 里找最近一次 STATUS 报告，解析成 {key: value}。"""
        info = {}
        for _, text in reversed(lines[-400:]):
            t = text.strip()
            if t.startswith("---- status ----"):
                break
            if not t or t.startswith("---"):
                continue
            if ":" in t:
                k, v = t.split(":", 1)
                k = k.strip()
                if k in ("time", "uptime", "mode", "scan", "judge",
                         "log", "net", "report"):
                    info[k] = v.strip()
        return info

    def pull_status(self):
        st, spec, alarms = self.store.snapshot()
        lines = self.store.lines_snapshot()
        info = self._last_status(lines)
        age = time.time() - st["last_rx"] if st["last_rx"] else -1
        floor = spec["floor"] if spec else -1
        last_spec = "-"
        if spec and spec.get("when"):
            last_spec = time.strftime("%H:%M:%S", time.localtime(spec["when"]))
        parsed = ""
        if info:
            parsed = (
                "\n─────────────────────"
                "\n模式    : %s"
                "\n扫描    : %s"
                "\n判定    : %s"
                "\n本地日志: %s"
                "\n网络    : %s"
            ) % (info.get("mode", "-"), info.get("scan", "-"),
                 info.get("judge", "-"), info.get("log", "-"),
                 info.get("net", "-"))
        self.status.config(text=(
            "节点    : %d\n"
            "最后收包: %s\n"
            "帧数    : %d (SPEC %d / EVT %d / HB %d / TXT %d)\n"
            "CRC 错  : %d\n"
            "噪声底  : %d\n"
            "事件数  : %d（含收尾 CLOSED）\n"
            "最近频谱: %s（共 %d 行历史）"
        ) % (self.node.client_count(),
             ("%.1f s 前" % age) if age >= 0 else "无",
             st["frames"], st["spec"], st["evt"], st["hb"],
             st.get("txt", 0),
             st["crc_err"], floor, len(alarms), last_spec, len(self.rows))
            + parsed)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--port", type=int, default=8080)
    ap.add_argument("--csv", default="data")
    ap.add_argument("--fake", action="store_true")
    ap.add_argument("--topmost", action="store_true",
                    help="窗口置顶，演示用")
    args = ap.parse_args()

    store = srv.FrameStore(None if args.fake else args.csv)
    node = srv.NodeServer(store, "0.0.0.0", args.port)

    stop = threading.Event()
    if args.fake:
        threading.Thread(target=srv.fake_feed, args=(store, stop),
                         daemon=True).start()

    root = tk.Tk()
    if args.topmost:
        root.attributes("-topmost", True)
    app = App(root, store, node)
    try:
        root.mainloop()
    finally:
        stop.set()
        node.close()
        store.close()
    return app  # noqa: F821  (保持引用，避免被回收)


if __name__ == "__main__":
    main()
