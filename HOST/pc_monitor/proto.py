# -*- coding: utf-8 -*-
"""
proto.py —— FM_Monitor 帧编解码（与固件 MID/mid_proto.c 完全对齐）

帧格式：
    $FMM,<ver>,<devid>,<seq>,<ts>,<TYPE>,<payload...>*<CRC16>\\r\\n

单独运行可以做自测：
    python proto.py
"""
from __future__ import annotations

import binascii

HEAD = "$FMM,"
VER = 1


def crc16(data: bytes) -> int:
    """CRC16-CCITT：多项式 0x1021，初值 0xFFFF。与固件 bsp_crc16() 一致。"""
    crc = 0xFFFF
    for b in data:
        crc ^= b << 8
        for _ in range(8):
            if crc & 0x8000:
                crc = ((crc << 1) ^ 0x1021) & 0xFFFF
            else:
                crc = (crc << 1) & 0xFFFF
    return crc


def build_frame(devid: int, seq: int, ts: int, ftype: str, payload: str = "") -> bytes:
    body = "%s%d,%02d,%d,%d,%s" % (HEAD, VER, devid, seq, ts, ftype)
    if payload:
        body += "," + payload
    crc = crc16(body.encode("ascii"))
    return ("%s*%04X\r\n" % (body, crc)).encode("ascii")


def parse_frame(line: bytes):
    """
    解析一帧。返回 dict 或 None。
    dict 字段：ver devid seq ts type payload raw
    """
    if isinstance(line, bytes):
        line = line.decode("ascii", "replace")
    line = line.strip()
    if not line.startswith("$"):
        return None
    star = line.rfind("*")
    if star < 0 or len(line) < star + 5:
        return None
    body = line[:star]
    try:
        crc_given = int(line[star + 1:star + 5], 16)
    except ValueError:
        return None
    if crc16(body.encode("ascii")) != crc_given:
        return None

    parts = body.split(",")
    if len(parts) < 6 or parts[0] != "$FMM":
        return None
    try:
        ver = int(parts[1])
        devid = int(parts[2])
        seq = int(parts[3])
        ts = int(parts[4])
    except ValueError:
        return None
    return {
        "ver": ver,
        "devid": devid,
        "seq": seq,
        "ts": ts,
        "type": parts[5],
        "payload": parts[6:],
        "raw": line,
    }


def build_cmd(verb: str, *args) -> bytes:
    body = "$CMD," + verb
    for a in args:
        body += "," + str(a)
    crc = crc16(body.encode("ascii"))
    return ("%s*%04X\r\n" % (body, crc)).encode("ascii")


def parse_spectrum(payload):
    """SPEC 帧载荷：[点数, 噪声底, rssi0, rssi1, ...] -> (点数组, 噪声底)"""
    n = int(payload[0])
    floor = int(payload[1])
    vals = [int(x) for x in payload[2:2 + n]]
    return vals, floor


def parse_text(payload):
    """TXT 帧载荷：text 里的逗号会被 split 拆开，这里按逗号拼回去。"""
    return ",".join(payload)


def parse_alarm(payload):
    """EVT 帧载荷：[freq, rssi, score, reason_hex, state, seq]"""
    return {
        "freq": int(payload[0]),
        "rssi": int(payload[1]),
        "score": int(payload[2]),
        "reason": int(payload[3], 16),
        "state": int(payload[4]),
        "seq": int(payload[5]),
    }


REASON_TEXT = {
    0x01: "不在白名单",
    0x02: "频点偏离栅格",
    0x04: "夜间时段",
    0x08: "场强突变",
    0x10: "频偏异常",
    0x20: "连续多轮命中",
}


def explain_reason(reason: int) -> str:
    out = [t for bit, t in REASON_TEXT.items() if reason & bit]
    return " + ".join(out) if out else "-"


# ---------------------------------------------------------------- 自测
TEST_VECTORS = [
    # (devid, seq, ts, type, payload)
    (1, 231, 1733558400, "HB", "0"),
    (1, 232, 1733558460, "EVT", "987,12,8,23,2,45"),
    (1, 233, 1733558520, "SPEC", "3,8,9,10,11"),
]


def selftest() -> int:
    print("=" * 60)
    print("CRC16 已知值检查")
    # CRC16-CCITT(0xFFFF, "123456789") = 0x29B1
    v = crc16(b"123456789")
    print("  crc16('123456789') = 0x%04X (期望 0x29B1) %s"
          % (v, "OK" if v == 0x29B1 else "FAIL"))
    ok = v == 0x29B1

    print("=" * 60)
    print("组帧 / 解帧 往返")
    for devid, seq, ts, typ, payload in TEST_VECTORS:
        frame = build_frame(devid, seq, ts, typ, payload)
        parsed = parse_frame(frame)
        good = (parsed is not None
                and parsed["seq"] == seq
                and parsed["type"] == typ
                and parsed["payload"] == payload.split(","))
        print("  %-70s %s" % (frame.strip().decode(), "OK" if good else "FAIL"))
        ok = ok and good

    print("=" * 60)
    print("命令帧")
    for verb, args in (("SCAN", ()), ("THR", (6,)), ("WLADD", (981, 5, 15))):
        frame = build_cmd(verb, *args)
        print("  %-40s" % frame.strip().decode())
    print("=" * 60)
    print("结果:", "全部通过" if ok else "有失败项")
    return 0 if ok else 1


if __name__ == "__main__":
    raise SystemExit(selftest())
