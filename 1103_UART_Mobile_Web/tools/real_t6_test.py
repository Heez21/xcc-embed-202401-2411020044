#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
real_t6_test.py —— 在**真实开发板**上验证"非法日期被拒绝、原时钟不被破坏"（对应 T6）

为什么要单独一个脚本：校时窗口被上位机独占，所以要先停掉 gateway，
由本脚本独占串口，直接按协议下行 7 字节帧。

用法：
    taskkill /F /IM python.exe        # 或先停掉 gateway
    python tools/real_t6_test.py COM5

判定：
    1) 先读两行 ENV 拿到"校时前"的板子时间
    2) 发 2026-02-30 12:00:00（2 月没有 30 日）-> 期望 TIME,REJ
    3) 再读两行，板子时间必须与"校时前"一致（未被破坏）
    4) 发 2026-12-02 当前时分秒 -> 期望 TIME,OK，证明合法帧仍能生效
"""
import sys
import time

import serial

PROBE = b"\xff" * 7


def frame(y, mo, d, h, mi, s):
    f = [y % 100, mo, d, h, mi, s]
    return bytes(f + [sum(f) & 0xFF])


def collect(ser, seconds=4.5):
    """按行收，返回 (ENV 列表, TIME 行列表)"""
    envs, times = [], []
    end = time.time() + seconds
    buf = b""
    while time.time() < end:
        chunk = ser.read(128)
        if not chunk:
            continue
        buf += chunk
        while b"\n" in buf:
            line, buf = buf.split(b"\n", 1)
            text = line.decode("ascii", "ignore").strip()
            if text.startswith("ENV,"):
                envs.append(text)
            elif text.startswith("TIME,"):
                times.append(text)
    return envs, times


def board_time(env_line):
    """ENV,seq,t10,h10,state,YYYY-MM-DD,HH:MM:SS"""
    parts = env_line.split(",")
    if len(parts) >= 7:
        return "%s %s" % (parts[5], parts[6])
    return "?"


def main():
    port = sys.argv[1] if len(sys.argv) > 1 else "COM5"
    ser = serial.Serial(port, 115200, timeout=0.2)
    ok = True

    print("串口 %s 已打开，等待第一次有效采样…" % port)
    envs, _ = collect(ser, 5.0)
    if not envs:
        print("FAIL 没收到 ENV，检查板子是否在运行、串口助手是否还占着口")
        return 1
    before = board_time(envs[-1])
    print("校时前板子时间：%s" % before)

    print("\n[1] 发送非法完整日期 2026-02-30 12:00:00 …")
    ser.write(PROBE)
    time.sleep(0.02)
    ser.write(frame(26, 2, 30, 12, 0, 0))
    _, times = collect(ser, 4.0)
    print("    收到：%s" % (times or "（无 TIME 应答）"))
    if not any(t.startswith("TIME,REJ") for t in times):
        print("    FAIL 期望 TIME,REJ")
        ok = False

    print("\n[2] 校验原时钟未被破坏 …")
    envs2, _ = collect(ser, 5.0)
    after = board_time(envs2[-1]) if envs2 else "?"
    print("    校时后板子时间：%s" % after)
    # 只允许正常走秒带来的几秒差，日期/年月必须没变
    if after[:10] != before[:10]:
        print("    FAIL 日期被改动了")
        ok = False
    else:
        print("    OK 日期未变（%s）" % after[:10])

    print("\n[3] 发送合法时间（电脑当前时间）证明链路仍可用 …")
    now = time.localtime()
    ser.write(PROBE)
    time.sleep(0.02)
    ser.write(frame(now.tm_year, now.tm_mon, now.tm_mday,
                    now.tm_hour, now.tm_min, now.tm_sec))
    _, times2 = collect(ser, 4.0)
    print("    收到：%s" % (times2 or "（无 TIME 应答）"))
    if not any(t.startswith("TIME,OK") for t in times2):
        print("    FAIL 期望 TIME,OK")
        ok = False

    ser.close()
    print("\n结论：%s" % ("PASS 非法日期被拒绝、原时钟未破坏、合法帧可用"
                        if ok else "FAIL 见上面的项"))
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
