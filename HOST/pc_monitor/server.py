# -*- coding: utf-8 -*-
"""
server.py —— FM_Monitor 上位机（TCP 服务端 + CSV 落盘 + 控制台）

节点的 ESP8266 是 TCP 客户端，所以 PC 这边必须是服务端。

用法：
    python server.py                      # 监听 0.0.0.0:8080
    python server.py --port 9000
    python server.py --csv data           # 落盘目录（默认 ./data）
    python server.py --fake               # 无硬件自测：自己造帧跑通链路

控制台命令（回车执行）：
    scan                  让节点立即扫一轮
    thr 6                 改门限
    period 300            改扫描周期
    wladd 981 5 15        加白名单
    wldel 981
    report                立即上报频谱
    status                看统计
    quit

按下 Ctrl+C 退出。
"""
from __future__ import annotations

import argparse
import collections
import csv
import os
import socket
import threading
import time

import proto

DEV = "01"


# ============================================================ 数据仓库
class FrameStore:
    """最近一次频谱、告警列表、统计。UI 直接读这里。"""

    def __init__(self, csv_dir: str | None = None):
        self.lock = threading.Lock()
        self.spectrum = None          # dict: ts, vals[], floor
        self.alarms = []              # 最近的告警，最新在最后
        self.max_alarms = 200
        self.stats = {
            "frames": 0,
            "spec": 0,
            "evt": 0,
            "hb": 0,
            "crc_err": 0,
            "last_rx": 0.0,
        }
        # 节点回显的行（STATUS / CAND 的回复），TXT 帧
        self.lines = collections.deque(maxlen=400)
        self.csv_dir = csv_dir
        self.csv_file = None
        self.csv_writer = None
        if csv_dir:
            os.makedirs(csv_dir, exist_ok=True)
            path = os.path.join(csv_dir, "frames.csv")
            new = not os.path.exists(path)
            self.csv_file = open(path, "a", newline="", encoding="utf-8")
            self.csv_writer = csv.writer(self.csv_file)
            if new:
                self.csv_writer.writerow(
                    ["wall_time", "devid", "seq", "ts", "type", "summary"])

            # 任务书要求"记录节目频道电平"：每轮频谱另存一份完整 206 点
            self.spec_csv = None
            self.spec_writer = None
            spath = os.path.join(csv_dir, "spectrum.csv")
            self.spec_new = not os.path.exists(spath)
            self.spec_csv = open(spath, "a", newline="", encoding="utf-8")
            self.spec_writer = csv.writer(self.spec_csv)
            if self.spec_new:
                self.spec_writer.writerow(
                    ["wall_time", "ts", "floor"] +
                    ["%.1fMHz" % (87.5 + i * 0.1) for i in range(206)])

    def on_frame(self, f: dict):
        with self.lock:
            self.stats["frames"] += 1
            self.stats["last_rx"] = time.time()
            summary = ""
            if f["type"] == "SPEC":
                self.stats["spec"] += 1
                try:
                    vals, floor = proto.parse_spectrum(f["payload"])
                    self.spectrum = {"ts": f["ts"], "vals": vals, "floor": floor,
                                     "when": time.time()}
                    summary = "floor=%d pts=%d" % (floor, len(vals))
                    self.write_spectrum_csv(f["ts"], floor, vals)
                except Exception as exc:                    # noqa: BLE001
                    summary = "parse error: %s" % exc
            elif f["type"] == "EVT":
                self.stats["evt"] += 1
                try:
                    a = proto.parse_alarm(f["payload"])
                    a["when"] = time.time()
                    a["devid"] = f["devid"]
                    a["why"] = proto.explain_reason(a["reason"])
                    self.alarms.append(a)
                    if len(self.alarms) > self.max_alarms:
                        self.alarms = self.alarms[-self.max_alarms:]
                    summary = "%.1fMHz score=%d %s" % (
                        a["freq"] / 10.0, a["score"], a["why"])
                except Exception as exc:                    # noqa: BLE001
                    summary = "parse error: %s" % exc
            elif f["type"] == "TXT":
                self.stats["txt"] = self.stats.get("txt", 0) + 1
                text = proto.parse_text(f["payload"])
                self.lines.append((time.time(), text))
                print("[node] " + text)
            elif f["type"] == "HB":
                self.stats["hb"] += 1
                summary = "heartbeat"
            else:
                summary = ",".join(f["payload"])

            if self.csv_writer:
                self.csv_writer.writerow([
                    time.strftime("%Y-%m-%d %H:%M:%S"),
                    f["devid"], f["seq"], f["ts"], f["type"], summary])
                self.csv_file.flush()

    def lines_snapshot(self):
        """节点回传的 TXT 行（STATUS / CAND / LIST 的回复）。"""
        with self.lock:
            return list(self.lines)

    def write_spectrum_csv(self, ts, floor, vals):
        """把一整轮 206 点电平追加进 spectrum.csv。"""
        if self.spec_writer is None:
            return
        try:
            # 帧里可能被抽稀（103 点），按比例还原到 206，方便 Excel 直接看
            n = len(vals)
            if n == 206:
                row = list(vals)
            else:
                row = [int(vals[min(n - 1, (i * n) // 206)]) for i in range(206)]
            self.spec_writer.writerow(
                [time.strftime("%Y-%m-%d %H:%M:%S"), ts, floor] + row)
            self.spec_csv.flush()
        except Exception:                                   # noqa: BLE001
            pass

    def snapshot(self):
        with self.lock:
            return (dict(self.stats),
                    None if self.spectrum is None else dict(self.spectrum),
                    list(self.alarms))

    def close(self):
        if self.csv_file:
            self.csv_file.close()


# ============================================================ TCP 服务端
class NodeServer:
    def __init__(self, store: FrameStore, host="0.0.0.0", port=8080):
        self.store = store
        self.sock = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
        self.sock.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
        self.sock.bind((host, port))
        self.sock.listen(4)
        self.clients = []
        self.lock = threading.Lock()
        self.running = True
        self.thread = threading.Thread(target=self._accept_loop, daemon=True)
        self.thread.start()

    # -- 内部 --
    def _accept_loop(self):
        while self.running:
            try:
                conn, addr = self.sock.accept()
            except OSError:
                break
            print("[net] 节点接入 %s:%d" % addr)
            with self.lock:
                self.clients.append(conn)
            # 一接上就给它对时：夜间判据需要可信时间（比在固件里做 SNTP 简单可靠）
            try:
                conn.sendall(proto.build_cmd("TIME", int(time.time())))
                print("[net] 已下发时间")
            except OSError:
                pass
            threading.Thread(target=self._client_loop, args=(conn, addr),
                             daemon=True).start()

    def _client_loop(self, conn: socket.socket, addr):
        buf = b""
        try:
            # ESP 复位/掉线时不会发 FIN，PC 端旧连接会一直挂着（节点数越攒越多）。
            # 正常节点 30s 一条心跳，90s 内一定有数据；超时没数据就当死连接清掉。
            conn.settimeout(90.0)
            while self.running:
                try:
                    chunk = conn.recv(512)
                except socket.timeout:
                    print("[net] 节点超时无数据，断开 %s:%d" % addr)
                    break
                if not chunk:
                    break
                buf += chunk
                while b"\n" in buf:
                    line, buf = buf.split(b"\n", 1)
                    f = proto.parse_frame(line)
                    if f is None:
                        if line.strip():
                            self.store.stats["crc_err"] += 1
                            print("[crc] 丢弃:", line[:80])
                        continue
                    self.store.on_frame(f)
        except OSError:
            pass
        finally:
            with self.lock:
                if conn in self.clients:
                    self.clients.remove(conn)
            conn.close()
            print("[net] 节点断开 %s:%d" % addr)

    # -- 对外 --
    def send_cmd(self, verb: str, *args) -> int:
        frame = proto.build_cmd(verb, *args)
        n = 0
        dead = []
        with self.lock:
            for c in list(self.clients):
                try:
                    c.sendall(frame)
                    n += 1
                except OSError:
                    dead.append(c)
        # 发失败的连接（ESP 已经复位/掉线）顺手清理，别让"节点数"虚高
        for c in dead:
            with self.lock:
                if c in self.clients:
                    self.clients.remove(c)
            try:
                c.close()
            except OSError:
                pass
        return n

    def client_count(self) -> int:
        with self.lock:
            return len(self.clients)

    def close(self):
        self.running = False
        try:
            self.sock.close()
        except OSError:
            pass


# ============================================================ 假数据（无硬件自测）
def fake_feed(store: FrameStore, stop: threading.Event):
    """自己造帧，用来在没有板子时验证上位机链路与 CRC 对齐。"""
    seq = 0
    ts = int(time.time())
    while not stop.is_set():
        seq += 1
        vals = [3 + (i % 5) for i in range(206)]
        # 造三个"台"
        for f in (881, 955, 981):
            idx = f - 875
            if 0 <= idx < 206:
                vals[idx] = 12
        store.on_frame(proto.parse_frame(
            proto.build_frame(1, seq, ts, "HB", "0")))
        store.on_frame(proto.parse_frame(
            proto.build_frame(1, seq, ts, "SPEC",
                              ",".join(["206", "3"] + [str(v) for v in vals]))))
        if seq % 5 == 0:
            store.on_frame(proto.parse_frame(
                proto.build_frame(1, seq, ts, "EVT", "987,12,8,35,2,%d" % seq)))
        ts += 5
        stop.wait(5)


# ============================================================ 控制台
HELP = """命令:
  scan | thr <1-15> | period <10-3600> | wladd <f> [lo] [hi] | wldel <f>
  report | time | cand [pct] | status | list | build | commit [pct]
  wsave | wlclear | help | quit

  建库流程: build（进入建库期）→ 等若干轮 → cand 看候选 → commit 60（提交并转监测）
  注意: 节点的 STATUS/CAND/LIST 回复以 TXT 帧返回，直接打印在下面"""


def console(server: NodeServer, store: FrameStore):
    while True:
        try:
            line = input("fmm> ").strip()
        except (EOFError, KeyboardInterrupt):
            return
        if not line:
            continue
        parts = line.split()
        cmd = parts[0].lower()

        if cmd in ("quit", "exit"):
            return
        if cmd == "help":
            print(HELP)
            continue
        if cmd == "status":
            st, spec, alarms = store.snapshot()
            print("节点连接数: %d" % server.client_count())
            print("帧统计    : %s" % st)
            if spec:
                print("最近频谱  : ts=%d 噪声底=%d 点数=%d"
                      % (spec["ts"], spec["floor"], len(spec["vals"])))
            if alarms:
                a = alarms[-1]
                print("最近告警  : %.1f MHz score=%d (%s)"
                      % (a["freq"] / 10.0, a["score"], a["why"]))
            # 顺便向节点要一份运行状态（TXT 帧回显）
            n = server.send_cmd("STATUS")
            print("已请求节点状态 ->%d 个节点，稍等 1~2 秒看下面回传" % n)
            continue

        verb = cmd.upper()
        args = parts[1:]
        if cmd == "scan":
            n = server.send_cmd("SCAN")
        elif cmd == "thr":
            n = server.send_cmd("THR", *args)
        elif cmd == "period":
            n = server.send_cmd("PERIOD", *args)
        elif cmd == "wladd":
            n = server.send_cmd("WLADD", *args)
        elif cmd == "wldel":
            n = server.send_cmd("WLDEL", *args)
        elif cmd == "cand":
            server.send_cmd("CAND", *args)
            print("已请求候选表，等 1~2 秒看节点回传")
        elif cmd == "report":
            n = server.send_cmd("REPORT")
        elif cmd == "time":
            n = server.send_cmd("TIME", int(time.time()))
            print("已对时: %s" % time.strftime("%Y-%m-%d %H:%M:%S"))
        elif cmd == "build":
            n = server.send_cmd("BUILD")
            print("已进入建库期（关告警、清统计）")
        elif cmd == "commit":
            n = server.send_cmd("COMMIT", *(args or ["60"]))
            print("已提交候选 -> 白名单 -> 监测模式")
        elif cmd == "wsave":
            n = server.send_cmd("WSAVE")
            print("已请求保存白名单到 Flash")
        elif cmd == "wlclear":
            n = server.send_cmd("WLCLEAR")
            print("已清空白名单")
        elif cmd == "list":
            n = server.send_cmd("LIST")
            print("已请求白名单，稍等 1~2 秒看节点回传")
        else:
            print(HELP, "未知命令:", verb)
            continue
        print("已下发 ->%d 个节点" % n)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--host", default="0.0.0.0")
    ap.add_argument("--port", type=int, default=8080)
    ap.add_argument("--csv", default="data")
    ap.add_argument("--fake", action="store_true", help="无硬件自测模式")
    args = ap.parse_args()

    store = FrameStore(None if args.fake else args.csv)
    server = NodeServer(store, args.host, args.port)
    print("监听 %s:%d  落盘目录: %s" % (args.host, args.port,
                                        "(自测模式,不落盘)" if args.fake else args.csv))
    print("把节点的 SSID/密码/本机IP/端口配好，或者用串口命令 NET 现场改。")
    print(HELP)

    stop = threading.Event()
    if args.fake:
        threading.Thread(target=fake_feed, args=(store, stop), daemon=True).start()

    try:
        console(server, store)
    finally:
        stop.set()
        server.close()
        store.close()
        print("已退出")


if __name__ == "__main__":
    main()
