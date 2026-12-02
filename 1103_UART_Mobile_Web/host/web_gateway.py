#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
web_gateway.py —— 串口到网络的网关（电脑端上位机）

职责（严格按实验要求的"缓存"模型）：
  1. 后台线程独占串口，持续读字节 -> 按行切分 -> 解析 ENV/ERR/ACK/TIME
  2. 只保留"最新一条有效样本 + 接收时刻 + 最近 180 条历史"，全部在内存里
  3. HTTP 服务只读内存缓存：网页每秒请求一次，绝不因为网页刷新而重新打开
     串口、也绝不重新触发一次采集
  4. 校时：POST /api/time 立刻回 202（只表示排队），真正的结果要等开发板
     回 TIME,OK / TIME,REJ 才更新，网页据此显示"已确认/被拒绝/超时"

用法：
    python web_gateway.py --port COM3                 # 真实硬件
    python web_gateway.py --list                      # 列出串口
    python web_gateway.py --simulate                  # 软件模拟（仅联调界面）
    python web_gateway.py --port COM3 --http-port 8766

依赖：pip install pyserial
"""

import argparse
import json
import os
import queue
import re
import socket
import subprocess
import sys
import threading
import time
from datetime import datetime
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer

HERE = os.path.dirname(os.path.abspath(__file__))
WEB_DIR = os.path.join(os.path.dirname(HERE), "web")

HISTORY_CAP = 180          # 历史最多 180 条，重启不保留（内存变量）
STALE_AFTER = 7.0          # 超过 7 秒没有有效样本 -> 过期
TIME_SYNC_TIMEOUT = 3.0    # 发帧后多久没收到 TIME 结果算超时（仍不等于成功）


# ----------------------------------------------------------------------------
# 缓存：整个程序只有这一份状态，HTTP 线程只读
# ----------------------------------------------------------------------------
class Cache:
    def __init__(self, port_name, baud, simulated):
        self.lock = threading.Lock()
        self.simulated = simulated
        self.port_name = port_name
        self.baud = baud

        self.connected = False
        self.board_version = None
        self.rx_lines = 0
        self.last_rx_mono = None       # 最近一次收到任何一行的时刻（monotonic）
        self.last_frame_mono = None    # 最近一次收到 ENV 的时刻

        self.seq = None
        self.t10 = None                # 温度 ×10 整数
        self.h10 = None                # 湿度 ×10 整数
        self.board_time = None         # 开发板软件时钟 "YYYY-MM-DD HH:MM:SS"
        self.recv_time = None          # 电脑收到该样本的时刻 "HH:MM:SS"
        self.recv_date = None          # "YYYY-MM-DD"

        self.sensor_state = "UNKNOWN"  # OK / ERR / UNKNOWN
        self.sensor_code = None        # TOUT / WIDTH / SUM
        self.sensor_fails = 0

        self.history = []              # [{t, temp, humi}]

        self.sync_state = "idle"       # idle/queued/confirmed/rejected/timeout
        self.sync_at = None
        self.sync_error = None
        self.sync_target = None

        self.note = "等待串口"

    # -- 解析 -----------------------------------------------------------------
    def feed_line(self, line):
        line = line.strip()
        if not line:
            return
        with self.lock:
            self.rx_lines += 1
            self.last_rx_mono = time.monotonic()

            parts = line.split(",")
            tag = parts[0]

            if tag == "ENV" and len(parts) >= 6:
                try:
                    seq = int(parts[1])
                    t10 = int(parts[2])
                    h10 = int(parts[3])
                    st = parts[4]
                except ValueError:
                    return
                now = datetime.now()
                self.seq = seq
                self.t10 = t10
                self.h10 = h10
                self.board_time = "%s %s" % (parts[5], parts[6]) if len(parts) >= 7 else parts[5]
                self.recv_time = now.strftime("%H:%M:%S")
                self.recv_date = now.strftime("%Y-%m-%d")
                self.sensor_state = "OK" if st == "OK" else "ERR"
                self.sensor_code = None
                self.last_frame_mono = time.monotonic()
                self.note = "采集正常"

                self.history.append({
                    "t": self.recv_time,
                    "temp": t10 / 10.0,
                    "humi": h10 / 10.0,
                    "seq": seq,
                })
                if len(self.history) > HISTORY_CAP:
                    del self.history[0:len(self.history) - HISTORY_CAP]

            elif tag == "ERR" and len(parts) >= 3:
                # 传感器失败：保留上一次的 t10/h10 与接收时间，只把状态标错
                self.sensor_state = "ERR"
                self.sensor_code = parts[1]
                try:
                    self.sensor_fails = int(parts[2])
                except ValueError:
                    pass
                self.note = "采集失败，保留上次读数"

            elif tag == "ACK":
                if len(parts) >= 3 and parts[1] in ("BOOT", "VER"):
                    self.board_version = parts[2]
                self.note = "板卡应答 %s" % ",".join(parts[1:])

            elif tag == "TIME":
                if len(parts) >= 3 and parts[1] == "OK":
                    self.sync_state = "confirmed"
                    self.sync_at = parts[2]
                    self.sync_error = None
                    self.note = "开发板已确认校时"
                else:
                    self.sync_state = "rejected"
                    self.sync_error = parts[2] if len(parts) >= 3 else "UNKNOWN"
                    self.note = "开发板拒绝校时：%s" % self.sync_error

    def mark_disconnected(self, why):
        with self.lock:
            self.connected = False
            self.note = "串口断开：%s" % why

    def mark_connected(self):
        with self.lock:
            self.connected = True
            self.note = "串口已连接"

    # -- 快照 -----------------------------------------------------------------
    def snapshot(self):
        now_mono = time.monotonic()
        now = datetime.now()
        with self.lock:
            age = None
            if self.last_frame_mono is not None:
                age = round(now_mono - self.last_frame_mono, 1)
            link_age = None
            if self.last_rx_mono is not None:
                link_age = round(now_mono - self.last_rx_mono, 1)

            stale = (age is None) or (age > STALE_AFTER)

            if self.sync_state == "queued" and self.sync_at is not None:
                pass  # 仍等待开发板回 TIME

            return {
                "server_time": now.strftime("%Y-%m-%d %H:%M:%S"),
                "simulated": self.simulated,
                "link": {
                    "connected": self.connected,
                    "port": self.port_name,
                    "baud": self.baud,
                    "board_version": self.board_version,
                    "rx_lines": self.rx_lines,
                    "idle": link_age,
                },
                "sample": {
                    "seq": self.seq,
                    "temp": None if self.t10 is None else self.t10 / 10.0,
                    "humi": None if self.h10 is None else self.h10 / 10.0,
                    "board_time": self.board_time,
                    "recv_time": self.recv_time,
                    "recv_date": self.recv_date,
                    "age": age,
                },
                "sensor": {
                    "state": self.sensor_state,
                    "code": self.sensor_code,
                    "fails": self.sensor_fails,
                    "text": self._sensor_text(),
                },
                "stale": stale,
                "stale_after": STALE_AFTER,
                "history": list(self.history),
                "history_cap": HISTORY_CAP,
                "time_sync": {
                    "state": self.sync_state,
                    "at": self.sync_at,
                    "error": self.sync_error,
                },
                "note": self.note,
            }

    def _sensor_text(self):
        if self.sensor_state == "OK":
            return "采集正常"
        if self.sensor_state == "ERR":
            return "采集异常 (%s)" % (self.sensor_code or "ERR")
        return "尚未采集"


# ----------------------------------------------------------------------------
# 协议编解码（与固件 proto.c 一一对应）
# ----------------------------------------------------------------------------
def build_time_frame(dt):
    """7 字节下行帧：YY MM DD hh mm ss CHK；CHK = 前 6 字节之和低 8 位"""
    fields = [dt.year % 100, dt.month, dt.day, dt.hour, dt.minute, dt.second]
    chk = sum(fields) & 0xFF
    return bytes(fields + [chk])


PROBE = b"\xff" * 7   # 帧前探测：0xFF 在任何字段位置都非法，必定被丢弃


# ----------------------------------------------------------------------------
# 真实串口：后台线程独占
# ----------------------------------------------------------------------------
class SerialWorker(threading.Thread):
    def __init__(self, cache, port, baud, auto_sync=True):
        super().__init__(daemon=True)
        self.cache = cache
        self.port = port
        self.baud = baud
        self.auto_sync = auto_sync
        self.cmds = queue.Queue()
        self.ser = None
        self.buf = b""
        self._last_seq = None            # 用于发现"序号回退=板子重启"
        self._last_auto_sync = 0.0       # 上次自动校时的 monotonic 时刻（冷却用）

    def submit_time(self, dt):
        self.cmds.put(("TIME", dt))

    def run(self):
        import serial  # 只有真实硬件模式才需要 pyserial

        while True:
            if self.ser is None:
                try:
                    self.ser = serial.Serial(self.port, self.baud, timeout=0.2)
                    self.buf = b""
                    self.cache.mark_connected()
                    time.sleep(0.1)
                    self.ser.write(b"@PING\r\n")     # 唤醒，板子回 ACK,PONG
                    time.sleep(0.05)
                    self.ser.write(b"@VER\r\n")      # 取协议版本，回 ACK,VER,V1.1
                    if self.auto_sync:
                        # 基础版没有 RTC，上电是 2026-01-01 00:00:00，
                        # 所以每次建立连接（含拔插重连）都用电脑本地时间自动下发一次。
                        # 想演示"手点校时"可加 --no-auto-sync 启动。
                        time.sleep(0.30)             # 等 @PING/@VER 应答走完
                        self.submit_time(datetime.now())
                        self._last_auto_sync = time.monotonic()
                        self._last_seq = None
                        print("[auto] 已下发自动校时：%s" %
                              datetime.now().strftime("%Y-%m-%d %H:%M:%S"))
                except Exception as exc:             # 端口被占用/拔出/换名
                    self.cache.mark_disconnected(str(exc))
                    time.sleep(3.0)
                    continue

            try:
                chunk = self.ser.read(256)
                if chunk:
                    self.buf += chunk
                    while b"\n" in self.buf:
                        line, self.buf = self.buf.split(b"\n", 1)
                        self.cache.feed_line(line.decode("ascii", "ignore"))
                self._check_resync()
                self._handle_cmds()
            except Exception as exc:
                self.cache.mark_disconnected(str(exc))
                try:
                    self.ser.close()
                except Exception:
                    pass
                self.ser = None
                time.sleep(1.0)

    def _check_resync(self):
        """板子复位 / 时钟跑偏时自动补一次校时。

        基础版没有 RTC：一旦按复位或拔插重连，板子时钟回到 2026-01-01，
        而"连上就校时"只做一次，所以必须持续盯着两个信号：
          1) 采集序号回退      -> 板子重启了
          2) 板子时间与电脑差太大 -> 时钟被重置或严重跑偏
        两次下发之间留冷却时间，避免校时帧发出后旧样本还没刷新就重复发。
        """
        if not self.auto_sync or self.ser is None:
            return
        now_mono = time.monotonic()
        if (now_mono - self._last_auto_sync) < 15.0:
            return
        seq = self.cache.seq
        board_time = self.cache.board_time
        if seq is None or not board_time:
            return

        reason = None
        if (self._last_seq is not None) and (seq < self._last_seq):
            reason = "开发板重启（序号 %d -> %d）" % (self._last_seq, seq)
        else:
            try:
                bt = datetime.strptime(board_time, "%Y-%m-%d %H:%M:%S")
                drift = (datetime.now() - bt).total_seconds()
                if abs(drift) > 30.0:
                    reason = "板上时间偏差 %.0f 秒" % drift
            except ValueError:
                pass
        self._last_seq = seq

        if reason is None:
            return
        self.submit_time(datetime.now())
        self._last_auto_sync = now_mono
        print("[auto] %s，已重新下发校时：%s" %
              (reason, datetime.now().strftime("%Y-%m-%d %H:%M:%S")))

    def _handle_cmds(self):
        while True:
            try:
                kind, payload = self.cmds.get_nowait()
            except queue.Empty:
                return
            if kind != "TIME":
                continue
            try:
                self.ser.write(PROBE)                # 先清边界
                time.sleep(0.02)
                self.ser.write(build_time_frame(payload))
            except Exception as exc:
                self.cache.mark_disconnected(str(exc))


# ----------------------------------------------------------------------------
# 软件模拟设备：只在 --simulate 下使用，网页会显示"非实板数据"
# ----------------------------------------------------------------------------
class SimWorker(threading.Thread):
    def __init__(self, cache):
        super().__init__(daemon=True)
        self.cache = cache
        self.cmds = queue.Queue()
        self.clock = datetime.now().replace(microsecond=0)
        self.seq = 1400
        self.tick = 0

    def submit_time(self, dt):
        self.cmds.put(("TIME", dt))

    def run(self):
        self.cache.mark_connected()
        self.cache.feed_line("ACK,BOOT,V1.1-SIM")
        nxt = time.time() + 2.1
        while True:
            try:
                kind, payload = self.cmds.get_nowait()
                if kind == "TIME":
                    self.clock = payload.replace(microsecond=0)
                    self.cache.feed_line("TIME,OK,%s" % self.clock.strftime("%Y-%m-%d %H:%M:%S"))
            except queue.Empty:
                pass

            if time.time() >= nxt:
                nxt += 2.1
                self.tick += 1
                # 确定性的缓慢漂移（不是随机数），只为把界面跑起来
                import math
                from datetime import timedelta
                t = 20.6 + 1.2 * math.sin(self.tick / 9.0)
                h = 62.0 + 6.0 * math.cos(self.tick / 11.0)
                self.seq += 1
                self.clock = self.clock + timedelta(seconds=2)
                self.cache.feed_line("ENV,%d,%d,%d,OK,%s" % (
                    self.seq, int(round(t * 10)), int(round(h * 10)),
                    self.clock.strftime("%Y-%m-%d,%H:%M:%S")))
            time.sleep(0.05)


# ----------------------------------------------------------------------------
# HTTP
# ----------------------------------------------------------------------------
class Handler(BaseHTTPRequestHandler):
    cache = None
    worker = None
    sync_counter = [0]

    def log_message(self, fmt, *args):     # 静音默认访问日志
        pass

    def _send(self, code, body, ctype="application/json; charset=utf-8", extra=None):
        data = body.encode("utf-8") if isinstance(body, str) else body
        self.send_response(code)
        self.send_header("Content-Type", ctype)
        self.send_header("Content-Length", str(len(data)))
        self.send_header("Cache-Control", "no-store")
        if extra:
            for k, v in extra.items():
                self.send_header(k, v)
        self.end_headers()
        self.wfile.write(data)

    def do_GET(self):
        path = self.path.split("?")[0]
        if path in ("/", "/index.html"):
            fp = os.path.join(WEB_DIR, "index.html")
            try:
                with open(fp, "rb") as f:
                    self._send(200, f.read(), "text/html; charset=utf-8")
            except OSError as exc:
                self._send(500, "index.html 缺失: %s" % exc, "text/plain; charset=utf-8")
        elif path == "/api/state":
            self._send(200, json.dumps(self.cache.snapshot(), ensure_ascii=False))
        elif path == "/api/health":
            self._send(200, json.dumps({"ok": True}, ensure_ascii=False))
        else:
            self._send(404, json.dumps({"ok": False, "error": "not found"}))

    def do_POST(self):
        path = self.path.split("?")[0]
        if path != "/api/time":
            self._send(404, json.dumps({"ok": False, "error": "not found"}))
            return

        Handler.sync_counter[0] += 1
        rid = Handler.sync_counter[0]

        # 用电脑本地时间作为校时源
        now = datetime.now().replace(microsecond=0)
        with self.cache.lock:
            self.cache.sync_state = "queued"
            self.cache.sync_at = None
            self.cache.sync_error = None
            self.cache.sync_target = now.strftime("%Y-%m-%d %H:%M:%S")

        self.worker.submit_time(now)

        # 202 Accepted：只表示"已排队"，不代表校时成功
        self._send(202, json.dumps({
            "status": "queued",
            "request_id": rid,
            "target": now.strftime("%Y-%m-%d %H:%M:%S"),
            "note": "已排队；请等待开发板回 TIME,OK 再显示成功",
        }, ensure_ascii=False))


def lan_ips():
    """列出本机所有可用的 IPv4 地址。

    直接读 ipconfig 而不是只问路由表：手机走的是"电脑开热点"时，
    热点网卡 192.168.137.1 才是手机该用的地址，而默认路由指向 WLAN，
    只取主 IP 会给出一个手机根本连不上的地址。
    """
    ips = []
    try:
        out = subprocess.run(["ipconfig"], capture_output=True, timeout=5,
                             errors="ignore").stdout or ""
        for m in re.finditer(r"IPv4[^:]*:\s*([0-9]+(?:\.[0-9]+){3})", out):
            ip = m.group(1)
            if not ip.startswith("127.") and not ip.startswith("169.254.") and ip not in ips:
                ips.append(ip)
    except Exception:
        pass
    if not ips:
        try:
            s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
            s.connect(("8.8.8.8", 80))
            ips.append(s.getsockname()[0])
            s.close()
        except Exception:
            pass
    # 热点地址排最前：手机连电脑热点时这是唯一能用的地址
    ips.sort(key=lambda x: 0 if x.startswith("192.168.137.") else 1)
    return ips


def main():
    ap = argparse.ArgumentParser(description="串口到网络的网关（DHT11_Web）")
    ap.add_argument("--port", help="串口号，如 COM3")
    ap.add_argument("--baud", type=int, default=115200)
    ap.add_argument("--http-port", type=int, default=8765)
    ap.add_argument("--simulate", action="store_true", help="软件模拟（非实板数据）")
    ap.add_argument("--no-auto-sync", dest="auto_sync", action="store_false",
                    help="关闭连上后自动校时（要手点网页按钮演示校时时用）")
    ap.set_defaults(auto_sync=True)
    ap.add_argument("--list", action="store_true", help="列出串口后退出")
    args = ap.parse_args()

    if args.list:
        try:
            from serial.tools import list_ports
        except ImportError:
            print("未安装 pyserial：pip install pyserial")
            return 2
        for p in list_ports.comports():
            print("%-8s %s" % (p.device, p.description))
        return 0

    if not args.simulate and not args.port:
        print("请指定 --port COMx（或用 --list 查看），联调界面可加 --simulate")
        return 2

    cache = Cache(args.port or "SIM", args.baud, args.simulate)
    worker = SimWorker(cache) if args.simulate else SerialWorker(cache, args.port, args.baud, args.auto_sync)
    worker.start()

    Handler.cache = cache
    Handler.worker = worker

    srv = ThreadingHTTPServer(("0.0.0.0", args.http_port), Handler)
    ips = lan_ips()

    print("=" * 62)
    print(" DHT11_Web 网关已启动  %s" % ("[软件模拟，非实板数据]" if args.simulate else ""))
    print(" 串口   : %s @ %d" % (cache.port_name, cache.baud))
    print(" 本机   : http://127.0.0.1:%d" % args.http_port)
    for ip in ips:
        tag = "热点" if ip.startswith("192.168.137.") else "局域网"
        print(" 手机(%s): http://%s:%d" % (tag, ip, args.http_port))
    if not ips:
        print(" 手机   : 未找到可用网卡地址，请检查网络")
    print(" 校时   : POST /api/time -> 202（排队），成功以 TIME,OK 为准")
    if not args.simulate:
        print(" 自动校时: %s" % ("开（连上就用电脑时间下发一次，--no-auto-sync 可关）"
                                if args.auto_sync else "关（只认网页按钮）"))
    print("=" * 62)

    try:
        srv.serve_forever()
    except KeyboardInterrupt:
        print("\n已停止")
    finally:
        srv.server_close()
    return 0


if __name__ == "__main__":
    sys.exit(main())
