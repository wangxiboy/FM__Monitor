# -*- coding: utf-8 -*-
"""
check_layers.py —— 分层纪律检查器

作用：改完代码跑一下，30 秒内知道有没有把"地基"踩坏。
比等链接报错更早发现问题，也方便 code review。

用法：
    python Docs/check_layers.py
"""
from __future__ import annotations

import io
import os
import re
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))

RULES = []
FAIL = []
WARN = []


def read(path):
    return io.open(path, encoding="utf-8", errors="replace").read()


def files(sub, ext=(".c", ".h")):
    d = os.path.join(ROOT, sub)
    out = []
    if not os.path.isdir(d):
        return out
    for name in sorted(os.listdir(d)):
        if name.endswith(ext):
            out.append(os.path.join(d, name))
    return out


def fail(msg):
    FAIL.append(msg)


def warn(msg):
    WARN.append(msg)


def check_mid_isolated():
    """MID 层不许认识硬件和 RTOS 具体实现"""
    bad = ("stm32f10x.h", "hw_port.h", "FreeRTOS.h", "task.h")
    for f in files("MID"):
        src = read(f)
        for inc in re.findall(r'#include\s+"([^"]+)"', src):
            if inc in bad:
                fail("%s 包含了 %s（MID 层只能依赖 BSP 与 os_port）"
                     % (os.path.relpath(f, ROOT), inc))


def check_bsp_not_register():
    """BSP 不许直接碰寄存器头（只能通过 hw_port）"""
    for f in files("BSP"):
        src = read(f)
        for inc in re.findall(r'#include\s+"([^"]+)"', src):
            if inc in ("stm32f10x.h", "core_cm3.h", "stm32f10x_conf.h"):
                fail("%s 包含了 %s（BSP 必须走 hw_port）"
                     % (os.path.relpath(f, ROOT), inc))


def check_port_only_one():
    """只有 Port 层可以包含 stm32f10x.h / FreeRTOS.h"""
    # stm32f10x_it.c 是中断向量表的落点，必须直接见 CMSIS，属合理例外
    allowed_hal = {"Port/hw_port_stm32f1.c", "Port/os_port_freertos.c",
                   "Port/syscalls.c", "Core/Src/stm32f10x_it.c"}
    for sub in ("Core/Src", "BSP", "MID", "Core/Inc"):
        for f in files(sub):
            rel = os.path.relpath(f, ROOT).replace("\\", "/")
            src = read(f)
            if "#include" in src:
                for inc in re.findall(r'#include\s+"([^"]+)"', src):
                    if inc == "stm32f10x.h" and rel not in allowed_hal:
                        fail("%s 包含了 stm32f10x.h（应改用 hw_port）" % rel)
                    if inc == "FreeRTOS.h" and rel not in allowed_hal:
                        fail("%s 包含了 FreeRTOS.h（应改用 os_port）" % rel)


def check_include_guards():
    for f in files("Core/Inc") + files("BSP") + files("MID") + files("Port"):
        if not f.endswith(".h"):
            continue
        src = read(f)
        if "#ifndef" not in src or "#define" not in src or "#endif" not in src:
            fail("%s 没有 include guard" % os.path.relpath(f, ROOT))


def check_no_malloc():
    for sub in ("Core/Src", "BSP", "MID", "Port"):
        for f in files(sub):
            if f.endswith("syscalls.c"):
                continue
            src = read(f)
            for m in re.finditer(r"\b(malloc|calloc|realloc|free)\s*\(", src):
                line = src[:m.start()].count("\n") + 1
                fail("%s:%d 用了动态内存（全工程禁止 malloc）"
                     % (os.path.relpath(f, ROOT), line))


def check_feature_switches():
    """每个 FM_ENABLE_xxx 开关，应该在某处被 #if 用到"""
    cfg = read(os.path.join(ROOT, "Core", "Inc", "app_config.h"))
    switches = re.findall(r"#define\s+(FM_ENABLE_\w+)", cfg)
    allsrc = ""
    for sub in ("Core/Src", "BSP", "MID"):
        for f in files(sub):
            allsrc += read(f)
    for sw in switches:
        # 允许三种写法：#if X / #if !X / #ifdef X
        hit = any(kind + sw in allsrc or kind + "!" + sw in allsrc
                  for kind in ("#if ", "#ifdef "))
        if not hit:
            warn("%s 已定义但没有被任何 #if 使用（要么补桩，要么删掉）" % sw)


def check_units():
    """频率必须用 0.1MHz 单位：检查有没有把 f10 当 MHz 用的痕迹"""
    for f in files("MID") + files("BSP"):
        src = read(f)
        if re.search(r"f15|freq_mhz|/ 1000\.0|/1000\.0", src):
            warn("%s 里出现了可疑的频率换算，确认单位仍是 0.1MHz" %
                 os.path.relpath(f, ROOT))


def check_stack_budget():
    """任务栈总和必须小于 FreeRTOS 堆"""
    cfg = read(os.path.join(ROOT, "Core", "Inc", "app_config.h"))
    frc = read(os.path.join(ROOT, "Port", "FreeRTOSConfig.h"))
    stacks = [int(x) for x in re.findall(r"#define\s+FM_TASK_\w+_STACK\s+(\d+)u", cfg)]
    m = re.search(r"configTOTAL_HEAP_SIZE\s+\( \( size_t \) \( (\d+) \) \)", frc)
    if not stacks or not m:
        warn("读不到栈配置或堆大小，跳过预算检查")
        return
    heap = int(m.group(1))
    need = sum(stacks) * 4 + 7 * 96      # 栈 + 每个 TCB 约 96B
    msg = "任务栈合计 %dB + TCB ≈ %dB，FreeRTOS 堆 %dB" % (
        sum(stacks) * 4, need, heap)
    if need > heap:
        fail(msg + " —— 堆不够，上电会 malloc failed")
    else:
        print("   [预算] %s，余量 %dB" % (msg, heap - need))


def check_todo():
    for sub in ("Core/Src", "BSP", "MID", "Port"):
        for f in files(sub):
            src = read(f)
            for i, line in enumerate(src.splitlines(), 1):
                if "TODO" in line or "FIXME" in line:
                    warn("%s:%d %s" % (os.path.relpath(f, ROOT), i, line.strip()[:70]))


def main():
    print("=" * 66)
    print(" 分层纪律检查  (%s)" % ROOT)
    print("=" * 66)

    checks = [
        ("MID 层不依赖硬件/RTOS", check_mid_isolated),
        ("BSP 层不直接碰寄存器", check_bsp_not_register),
        ("只有 Port 层包含 stm32f10x.h / FreeRTOS.h", check_port_only_one),
        ("所有头文件有 include guard", check_include_guards),
        ("禁用动态内存", check_no_malloc),
        ("功能开关都有对应 #if", check_feature_switches),
        ("频率单位一致性", check_units),
        ("任务栈预算", check_stack_budget),
        ("遗留 TODO/FIXME", check_todo),
    ]

    for name, fn in checks:
        before_f = len(FAIL)
        before_w = len(WARN)
        print("[检查] %s" % name)
        fn()
        if len(FAIL) > before_f:
            print("   -> 有错误")
        elif len(WARN) > before_w:
            print("   -> 有警告")

    print("=" * 66)
    if WARN:
        print("警告 %d 条：" % len(WARN))
        for w in WARN:
            print("  ! " + w)
    if FAIL:
        print("错误 %d 条：" % len(FAIL))
        for f in FAIL:
            print("  x " + f)
        print("=" * 66)
        print("结果：不通过")
        return 1
    print("结果：通过")
    return 0


if __name__ == "__main__":
    sys.exit(main())
