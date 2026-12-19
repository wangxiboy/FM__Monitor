# -*- coding: utf-8 -*-
"""
整个工程的一键核查脚本。
用法（在工程根目录）：
    python Docs/verify_all.py

检查四类东西：
  1. 源码里关键特性的"存在性"（有没有被回滚掉）
  2. 调用链的"可达性"（定义在、但没人调 —— 上一轮踩过 key_gpio_init 这个坑）
  3. 协议一致性（能解析的命令是否都有处理分支）
  4. Python 侧语法与帧编解码自测
"""
import ast
import io
import os
import re
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
os.chdir(ROOT)

ok = 0
bad = []
warn = []


def read(rel):
    return io.open(rel, encoding="utf-8").read()


def check(name, cond, detail=""):
    global ok
    if cond:
        ok += 1
        print("  [OK]   %s" % name)
    else:
        bad.append(name + ("  " + detail if detail else ""))
        print("  [FAIL] %s %s" % (name, detail))


def note(name, detail):
    warn.append(name + ("  " + detail if detail else ""))
    print("  [WARN] %s %s" % (name, detail))


def all_src():
    txt = ""
    for sub in ("Core/Src", "Core/Inc", "BSP", "MID", "Port"):
        for fn in os.listdir(sub):
            if fn.endswith((".c", ".h")):
                txt += read(os.path.join(sub, fn))
    return txt


SRC = all_src()


print("=" * 62)
print("1) 关键特性是否还在（上一轮被回滚过的那些）")
print("=" * 62)
check("TXT 帧组帧 proto_pack_text", "proto_pack_text" in SRC)
check("网络文本队列 net_send_text", "net_send_text" in SRC)
check("TXT 发送节拍 flush_text", "flush_text" in SRC)
check("STATUS/CAND/LIST 命令枚举", all(x in SRC for x in
      ("CMD_GET_STATUS", "CMD_GET_CAND", "CMD_WL_LIST")))
check("命令分支：STATUS 报告", "app_report_status(" in read("Core/Src/app_tasks.c"))
check("命令分支：CAND 报告", "app_report_candidates(" in read("Core/Src/app_tasks.c"))
check("命令分支：LIST 报告", "app_report_whitelist(" in read("Core/Src/app_tasks.c"))
check("配网参数落盘 db_net_save", "db_net_save" in SRC)
check("配网参数上电读取 db_net_load",
      "db_net_load" in read("Core/Src/app_tasks.c"))
check("ESP 静默死链检测", "link silent" in read("BSP/bsp_esp8266.c"))
check("ESP 重连前 CIPCLOSE", "AT+CIPCLOSE" in read("BSP/bsp_esp8266.c"))
check("ESP 等 '>' 期间不丢字节",
      "feed_bytes(&c, 1u)" in read("BSP/bsp_esp8266.c"))
check("看门狗启用 hw_wdg_init", "hw_wdg_init" in read("Core/Src/app_tasks.c"))
check("看门狗按开关包裹", "#if FM_ENABLE_WDG" in SRC)

print()
print("=" * 62)
print("2) 调用链可达性（定义在但没人调 → 等于死代码）")
print("=" * 62)

tasks = read("Core/Src/app_tasks.c")
check("MonTask 消费命令队列 cmd_drain()", "cmd_drain();" in tasks)
check("handle_cmd 被 cmd_drain 调用", "handle_cmd(&c)" in tasks)
check("emit_to_net 接到 app_report", "app_report_status(emit_to_net)" in tasks)
check("网络命令回调 on_net_cmd 注册", "net_set_cmd_cb(on_net_cmd)" in tasks)

hw = read("Port/hw_port_stm32f1.c")
check("hw_init 里初始化按键 key_gpio_init()", "key_gpio_init();" in hw)
check("hw_init 里初始化 LED", "led_init();" in hw)

judge = read("MID/mid_judge.c")
check("判定调用了细扫 tea5767_tune_khz/measure_khz",
      ("tea5767_tune_khz" in judge or "tea5767_measure_khz" in judge))
check("TEA5767 kHz 辅助函数有定义",
      "static uint32_t f_khz_to_pll(uint32_t f_khz)\n{" in read("BSP/bsp_tea5767.c")
      and "static void build_regs_pll(uint32_t pll, uint8_t *r)\n{" in read("BSP/bsp_tea5767.c"))

check("判定调用了告警状态机 alarm_step",
      "alarm_step" in read("MID/mid_judge.c"))
check("建库统计 wlb_feed 被调用", "wlb_feed(&spec)" in tasks)
check("提交 wlb_commit 被调用", "wlb_commit(" in tasks)
check("console 里 NET 会落盘", "db_net_save" in read("Core/Src/app_console.c"))

print()
print("=" * 62)
print("3) 协议一致性：能解析的命令是否都有处理分支")
print("=" * 62)
proto = read("MID/mid_proto.c")
parsed = set(re.findall(r"cmd->cmd = (CMD_\w+)", proto))
handled = set(re.findall(r"case (CMD_\w+)", tasks))
missing = sorted(parsed - handled)
check("解析出的命令全部有分支", not missing, "缺失: %s" % missing)
print("    解析 %d 条 / 处理 %d 条" % (len(parsed), len(handled)))

print()
print("=" * 62)
print("3.5) 固件解析动词 vs 上位机下发动词")
print("=" * 62)
_fw_verbs = set(re.findall(r'strncmp\(p, "([A-Z]+)[",]', read("MID/mid_proto.c")))
_pc = read("HOST/pc_monitor/server.py") + read("HOST/pc_monitor/ui.py")
_pc_verbs = set(re.findall(r'(?:send_cmd|send)\("([A-Z]+)"', _pc))
_missing = sorted(_pc_verbs - _fw_verbs)
check("固件解析动词覆盖上位机全部命令",
      not _missing, "固件缺: %s" % _missing)
print("    固件 %d 个 / 上位机 %d 个" % (len(_fw_verbs), len(_pc_verbs)))

check("上电从 Flash 恢复工作模式", "db_mode_get()" in read("Core/Src/app_tasks.c"))
check("THR 同步到告警状态机",
      "alarm_set_threshold" in read("MID/mid_judge.c"))

print()
print("=" * 62)
print("4) 串口命令与上位机")
print("=" * 62)
con = read("Core/Src/app_console.c")
cmds = set(re.findall(r'strcmp\(verb, "([A-Z]+)"\)', con))
for c in ("STATUS", "SCAN", "DUMP", "THR", "PERIOD", "BUILD", "CAND",
          "COMMIT", "MODE", "WLCLEAR", "WSAVE", "NET", "DBG"):
    check("串口命令 %s" % c, c in cmds)
print("    共 %d 条命令" % len(cmds))

ui = read("HOST/pc_monitor/ui.py")
srv = read("HOST/pc_monitor/server.py")
pr = read("HOST/pc_monitor/proto.py")
for t in ("① 进入建库期", "② 提交白名单", "清空白名单", "看候选表 CAND",
          "看状态 STATUS", "看白名单", "节点回传"):
    check("界面元素 %s" % t, t in ui)
check("server 处理 TXT 帧", 'f["type"] == "TXT"' in srv)
check("server 提供 lines_snapshot", "def lines_snapshot" in srv)
check("proto 提供 parse_text", "def parse_text" in pr)

for f in ("HOST/pc_monitor/ui.py", "HOST/pc_monitor/server.py",
          "HOST/pc_monitor/proto.py"):
    try:
        ast.parse(read(f))
        check("语法 %s" % f, True)
    except SyntaxError as e:
        check("语法 %s" % f, False, str(e))

print()
print("=" * 62)
print("5) 帧编解码自测（PC 端与固件同一套 CRC）")
print("=" * 62)
sys.path.insert(0, os.path.join(ROOT, "HOST", "pc_monitor"))
try:
    import proto as P
    r = P.selftest()
    # selftest() 成功返回 0（打印"结果: 全部通过"），不能按 bool 判
    check("proto.selftest", r in (0, None, True), "返回值 %r" % (r,))
    fr = P.build_frame(1, 7, 1700000000, "TXT", "idx  freq  hits, lv 6..11")
    pa = P.parse_frame(fr)
    check("TXT 往返（含逗号）",
          pa["type"] == "TXT" and P.parse_text(pa["payload"]) == "idx  freq  hits, lv 6..11")
except Exception as exc:                                   # noqa: BLE001
    check("proto 自测", False, str(exc))

print()
print("=" * 62)
print("6) 源码规模")
print("=" * 62)
cfiles, clines = 0, 0
for sub in ("Core/Inc", "Core/Src", "BSP", "MID", "Port"):
    for fn in os.listdir(sub):
        if fn.endswith((".c", ".h")):
            cfiles += 1
            clines += len(read(os.path.join(sub, fn)).split("\n"))
pyfiles = [f for f in os.listdir("HOST/pc_monitor") if f.endswith(".py")]
print("    C 源/头 %d 个，%d 行" % (cfiles, clines))
print("    上位机 py %d 个" % len(pyfiles))

print()
print("=" * 62)
if bad:
    print("结果：%d 项通过，%d 项失败，%d 项警告" % (ok, len(bad), len(warn)))
    for b in bad:
        print("   FAIL:", b)
else:
    print("结果：全部通过（%d 项），警告 %d 项" % (ok, len(warn)))
for w in warn:
    print("   WARN:", w)
sys.exit(1 if bad else 0)
