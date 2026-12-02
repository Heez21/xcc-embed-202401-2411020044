#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
selftest.py —— 协议与缓存的可复现自检（纯软件，不代替实板验收）

为什么要有它：
    实验要求"在可控测试副本中制造 1—6 字节错位，验证上位机能重同步"，
    并且"不得用随机数据代替可复现测试"。这里把固件 proto.c 的解析状态机
    逐条移植到 Python（字段顺序、越界规则、校验和一致），用确定的字节序列
    复现各种边界情况，任何人跑一遍都能得到同样的结果。

运行：python host/selftest.py
"""

import os
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

PROBE = b"\xff" * 7


# ----------------------------------------------------------------------------
# 固件解析状态机（与 Core/Src/proto.c 一一对应）
# ----------------------------------------------------------------------------
def days_in_month(year2, month):
    dim = [31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31]
    if month < 1 or month > 12:
        return 0
    y = 2000 + year2
    leap = (y % 4 == 0 and y % 100 != 0) or (y % 400 == 0)
    if month == 2 and leap:
        return 29
    return dim[month - 1]


class DeviceFSM:
    """只实现二进制下行部分，用来验证重同步行为"""

    def __init__(self):
        self.buf = bytearray(7)
        self.idx = 0
        self.resync = 0
        self.ok = 0
        self.bad = 0
        self.clock = None

    def feed(self, data):
        """返回最后一次事件（'OK' / 'SUM' / 'RANGE' / None）"""
        ev = None
        for b in data:
            ev = self._byte(b)
        return ev

    def _byte(self, b):
        while True:
            i = self.idx

            if i == 0:
                if b == 0xFF:
                    self.resync += 1
                    return None
                if b > 99:
                    return None
                self.buf[0] = b
                self.idx = 1
                return None

            if i == 1:
                if not (1 <= b <= 12):
                    self.idx = 0
                    continue          # 当前字节重新当帧首（对应 proto.c 的 goto redo）
                self.buf[1] = b
                self.idx = 2
                return None

            if i == 2:
                if not (1 <= b <= days_in_month(self.buf[0], self.buf[1])):
                    self.idx = 0
                    continue
                self.buf[2] = b
                self.idx = 3
                return None

            if i == 3:
                if b > 23:
                    self.idx = 0
                    continue
                self.buf[3] = b
                self.idx = 4
                return None

            if i == 4:
                if b > 59:
                    self.idx = 0
                    continue
                self.buf[4] = b
                self.idx = 5
                return None

            if i == 5:
                if b > 59:
                    self.idx = 0
                    continue
                self.buf[5] = b
                self.idx = 6
                return None

            # 第 7 字节：校验和
            self.idx = 0
            chk = sum(self.buf[0:6]) & 0xFF
            if chk != b:
                self.bad += 1
                return "SUM"
            self.ok += 1
            self.clock = tuple(self.buf[0:6])
            return "OK"


def frame(yy, mm, dd, hh, mi, ss):
    f = [yy, mm, dd, hh, mi, ss]
    return bytes(f + [sum(f) & 0xFF])


# ----------------------------------------------------------------------------
# 测试
# ----------------------------------------------------------------------------
PASS, FAIL = "PASS", "FAIL"
results = []


def check(name, cond, detail=""):
    results.append((PASS if cond else FAIL, name, detail))
    print("  [%s] %s%s" % (PASS if cond else FAIL, name, ("  " + detail) if detail else ""))


def test_normal():
    print("\n1) 正常帧")
    dev = DeviceFSM()
    ev = dev.feed(PROBE + frame(26, 12, 1, 14, 30, 5))
    check("探测 + 合法帧 -> OK", ev == "OK", "clock=%s" % (dev.clock,))
    check("时钟等于发送值", dev.clock == (26, 12, 1, 14, 30, 5), str(dev.clock))
    check("探测字节被丢弃 7 次", dev.resync == 7, "resync=%d" % dev.resync)


def test_misalign():
    print("\n2) 1—6 字节错位 + 0xFF 探测 -> 必须重同步")
    ok_all = True
    for k in range(1, 7):
        dev = DeviceFSM()
        # 先塞 k 个"半截帧"字节，模拟上一次被打断
        prefix = frame(26, 12, 1, 9, 8, 7)[:k]
        dev.feed(prefix)
        ev = dev.feed(PROBE + frame(26, 12, 1, 14, 30, 5))
        good = (ev == "OK" and dev.clock == (26, 12, 1, 14, 30, 5))
        ok_all = ok_all and good
        check("%d 字节错位后重同步" % k, good,
              "ev=%s clock=%s" % (ev, dev.clock))
    check("六种错位全部收敛", ok_all)


def test_probe_compare():
    print("\n3) 为什么用 0xFF 而不是 0x00")
    # 目标帧特意取 YY=06（2006 年）：0x00 恰好能被当成"2000 年"的帧首留在缓冲里
    target = frame(6, 12, 1, 14, 30, 5)

    dev00 = DeviceFSM()
    ev_probe00 = dev00.feed(b"\x00" * 7)
    ev00 = dev00.feed(target)

    devff = DeviceFSM()
    ev_probeff = devff.feed(PROBE)
    evff = devff.feed(target)

    check("0x00 探测后真实帧错位被拒（校时不生效）",
          ev00 != "OK" and dev00.clock is None,
          "探测事件=%s，发帧事件=%s，时钟=%s" % (ev_probe00, ev00, dev00.clock))
    check("0xFF 探测后立即对齐",
          evff == "OK" and devff.clock == (6, 12, 1, 14, 30, 5),
          "探测被丢弃 %d 次（无多余事件）" % devff.resync)
    print("     理由：0x00 在 YY 位置是合法的（2000 年），会被当成帧首吞进去；")
    print("           0xFF 在 YY/月/日/时/分/秒任何位置都非法（2255 年、255 月…），")
    print("           所以整段 0xFF 只会被丢弃，边界必然回到 0。")


def test_reject():
    print("\n4) 非法日期/越界必须拒绝（T6）")
    cases = [
        ("2026-02-30（2 月没有 30 号）", frame(26, 2, 30, 10, 0, 0), "RANGE"),
        ("2026-13-01（月份 13）", frame(26, 13, 1, 10, 0, 0), "RANGE"),
        ("2026-04-31（4 月只有 30 天）", frame(26, 4, 31, 10, 0, 0), "RANGE"),
        ("2026-12-01 24:00:00（小时 24）", frame(26, 12, 1, 24, 0, 0), "RANGE"),
        ("2026-12-01 10:60:00（分钟 60）", frame(26, 12, 1, 10, 60, 0), "RANGE"),
    ]
    for name, f, _ in cases:
        dev = DeviceFSM()
        ev = dev.feed(PROBE + f)
        check("拒绝 %s" % name, ev != "OK" and dev.clock is None,
              "ev=%s，时钟未被写" % ev)

    dev = DeviceFSM()
    bad = bytearray(frame(26, 12, 1, 10, 0, 0))
    bad[6] = (bad[6] + 1) & 0xFF
    ev = dev.feed(PROBE + bytes(bad))
    check("拒绝校验和错误的帧", ev == "SUM" and dev.clock is None, "ev=%s" % ev)

    # 闰年 2 月 29 日必须被接受
    dev = DeviceFSM()
    ev = dev.feed(PROBE + frame(28, 2, 29, 10, 0, 0))
    check("接受 2028-02-29（闰年）", ev == "OK", "clock=%s" % (dev.clock,))


def test_cache():
    print("\n5) 上位机缓存行为（T7/T8 的数据侧）")
    import web_gateway as gw

    c = gw.Cache("TEST", 115200, True)
    c.mark_connected()

    for i in range(200):
        c.feed_line("ENV,%d,208,630,OK,2026-12-01,13:02:22" % (i + 1))
    snap = c.snapshot()
    check("历史最多 180 条", len(snap["history"]) == 180, "len=%d" % len(snap["history"]))
    check("最新样本为 20.8/63.0", snap["sample"]["temp"] == 20.8 and snap["sample"]["humi"] == 63.0)

    c.feed_line("ERR,TOUT,12,2026-12-01,13:02:24")
    snap = c.snapshot()
    check("ERR 保留上次读数", snap["sample"]["temp"] == 20.8, "temp=%s" % snap["sample"]["temp"])
    check("ERR 把状态标成异常", snap["sensor"]["state"] == "ERR", snap["sensor"]["text"])
    check("ERR 不覆盖接收时间", snap["sample"]["recv_time"] is not None)

    # 人为把"最近一帧时刻"推回 8 秒前，验证 7 秒过期
    c.last_frame_mono = time.monotonic() - 8.0
    snap = c.snapshot()
    check("超过 7 秒标记过期", snap["stale"] is True, "age=%s" % snap["sample"]["age"])

    c2 = gw.Cache("TEST", 115200, True)   # 未连接
    c2.feed_line("ENV,1,208,630,OK,2026-12-01,13:02:22")
    c2.mark_disconnected("模拟拔出")
    snap = c2.snapshot()
    check("断开时不显示正常", snap["link"]["connected"] is False and snap["note"].startswith("串口断开"))


def main():
    print("=" * 66)
    print(" DHT11_Web 协议自检（软件模拟，回放确定字节序列）")
    print("=" * 66)
    test_normal()
    test_misalign()
    test_probe_compare()
    test_reject()
    test_cache()

    bad = [r for r in results if r[0] == FAIL]
    print("\n" + "=" * 66)
    print(" 共 %d 项，通过 %d，失败 %d" % (len(results), len(results) - len(bad), len(bad)))
    print("=" * 66)
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
