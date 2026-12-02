# DHT11_Web —— STM32F407 温湿度上报 + 手机网页监测

从零手写的完整工程（CubeMX 配置 + Keil MDK 构建），不是从上一实验复制改造的：

- **固件**：`bsp_bus` / `bsp_lcd` / `bsp_seg` / `dht11` / `proto` / `app` 六个模块，全部可讲；
- **上位机**：Python 网关，串口线程 + 内存缓存 + HTTP(8765)；
- **手机页面**：深色科技风，大字温湿度、趋势、状态、校时按钮。

```
STM32F407 ──USART1(PA9/PA10 115200 8N1)──> USB 串口桥 ──COMx──> web_gateway.py ──HTTP 8765──> 手机
            文本 ENV/ERR/ACK/TIME                  独占串口        只读内存缓存          每秒轮询
            7 字节下行 + 0xFF 探测
```

开发板没有 Wi-Fi、没有 IP，它只是数据源；电脑是网关；手机访问的是**电脑的 IP**。

---

## 1. 当前状态

| 项 | 结果 |
|---|---|
| 固件编译 | **通过**：ROM 37.42 KB（Code 37.1 KB + RO 0.65 KB），RAM 1.72 KB，**0 error 0 warning** |
| 编译工具 | Keil MDK V5.21a + ARMCC **V5.06 update 0 (build 80)**，C99 + MicroLIB |
| 协议自检 | `python host/selftest.py` → **26 项全通过** |
| 上位机 + 网页 | 本机跑通（模拟模式验证页面、接口、202→确认链路） |
| 实板下载运行 | **未做**（编写时开发板未连到本机，无 CMSIS-DAP / COM 口） |
| 手机实机访问 | **未做**（需放行防火墙 8765） |

> 没做的项一律标"未实测"，不拿模拟数据顶替。逐项状态见 [docs/04_验收记录.md](docs/04_验收记录.md)。

---

## 2. 三条命令跑起来

```bash
# ① 固件：Keil 打开 MDK-ARM\DHT11_Web.uvprojx，F7 编译，F8 下载（看到 Verified OK）
#    也可以只用命令行验证编译：
bash tools/build_fw.sh

# ② 上位机
pip install pyserial
python host/web_gateway.py --list
python host/web_gateway.py --port COM3          # 或双击 host\run_gateway.bat COM3

# ③ 手机：连同一个热点，浏览器打开终端打印的  http://<电脑IP>:8765
```

出结果的完整步骤（含每一步该截什么图）见 **[docs/06_出结果步骤.md](docs/06_出结果步骤.md)**。

---

## 3. 目录结构

```
DHT11_Web/
├─ DHT11_Web.ioc                  CubeMX 配置（时钟树、FSMC、TIM6/7、USART1、GPIO）
├─ Core/
│  ├─ Inc/
│  │  ├─ main.h                   板级事实：FSMC 地址、DHT11/按键引脚、外设句柄
│  │  ├─ bsp_bus.h                FSMC 总线（NE4=LCD，NE3=数码管）
│  │  ├─ bsp_lcd.h                ILI9341 320x240 + 5x7 字模
│  │  ├─ bsp_seg.h                6 位数码管动态扫描
│  │  ├─ font5x7.h                自制字模（tools/font_gen.py 生成并逐字核对）
│  │  ├─ dht11.h / proto.h / app.h
│  │  └─ stm32f4xx_hal_conf.h     只开用到的 HAL 模块
│  └─ Src/
│     ├─ main.c                   时钟树 168MHz、TIM6/7、USART1、回调分发
│     ├─ bsp_bus.c                FSMC 引脚 + 两个片选时序
│     ├─ bsp_lcd.c                面板上电序列、开窗、填充、按行合并画字
│     ├─ bsp_seg.c                段码/位选表，1kHz 轮扫
│     ├─ dht11.c                  DWT 计时 + 临界区读 40 位
│     ├─ proto.c                  上行组帧、下行 7 字节解析、0xFF 重同步
│     ├─ app.c                    软件时钟、按键、界面刷新、2.1s 采样上报
│     ├─ stm32f4xx_it.c           中断入口（每个只有一份）
│     └─ system_stm32f4xx.c       CMSIS 系统文件（ST 原版）
├─ Drivers/                       ST HAL + CMSIS（厂商代码，未改动）
├─ MDK-ARM/
│  ├─ DHT11_Web.uvprojx           Keil 工程（AC5 update 3 build 300，含路径/宏/CMSIS-DAP 已配好）
│  └─ startup_stm32f407xx.s       ARM 语法启动文件
├─ host/
│  ├─ web_gateway.py              串口线程 + 缓存 + HTTP 8765 + 202 校时
│  ├─ selftest.py                 协议自检（26 项，无需硬件）
│  └─ run_gateway.bat             一键启动
├─ web/index.html                 手机页面
├─ tools/
│  ├─ build_fw.sh                 命令行编译（清单取自 uvprojx）
│  └─ font_gen.py                 字模生成 + 自检
├─ build/                         DHT11_Web.axf / .hex
└─ docs/                          01 协议 / 02 上位机 / 03 操作 / 04 验收 / 05 排错 / 06 出结果
```

---

## 4. 固件模块职责（答辩按这个讲）

| 模块 | 做什么 | 关键点 |
|---|---|---|
| `bsp_bus.c` | FSMC 时钟、22 根引脚、NE4/NE3 两套时序 | PE0/PE1 是按键，**不能**配成 FSMC |
| `bsp_lcd.c` | ILI9341 上电序列、开窗填充、5x7 点阵画字 | 画字按行合并连续点，一屏只需几十次填充 |
| `bsp_seg.c` | 6 位共阳数码管，1kHz 轮扫 | 写 16 位到 `0x68000000`，高字节位选低字节段码 |
| `dht11.c` | 起始信号 + 40 位脉宽解码 | DWT 计数计时；读 40 位期间关中断，4ms 不影响观感 |
| `proto.c` | 文本上行 + 7 字节下行 | `0xFF` 清边界；越界即把当前字节重当帧首 |
| `app.c` | 软件时钟、按键、界面、采样上报 | 上电等 2.1s，之后每 2.1s 一次；失败发 ERR 不发旧值 |

---

## 5. 协议速查

**上行（整行 ASCII，`\r\n` 结尾）**

```
ENV,<seq>,<t10>,<h10>,OK,<YYYY-MM-DD>,<HH:MM:SS>      例 ENV,12,208,630,OK,2026-12-01,15:10:06
ERR,<TOUT|WIDTH|SUM>,<fails>,<YYYY-MM-DD>,<HH:MM:SS>
ACK,PONG | ACK,VER,V1.1 | ACK,UNKNOWN,@XXX
TIME,OK,<YYYY-MM-DD HH:MM:SS> | TIME,REJ,RANGE | TIME,REJ,SUM
```

**下行（7 字节，无帧头）**

```
YY MM DD hh mm ss SUM        SUM = 前 6 字节累加和 & 0xFF
发帧前先发 7 个 0xFF 清边界：0xFF 在任何字段位都非法，只会被丢；
0x00 不行，它是合法年份（2000），会被当帧首吞掉。
```

推导见 [docs/01_协议说明.md](docs/01_协议说明.md)。

---

## 6. 硬件配置（不可改）

| 项 | 值 |
|---|---|
| 时钟 | HSE 8 MHz → SYSCLK 168 MHz，APB1 42 MHz（定时器 84 MHz），APB2 84 MHz |
| TIM6 | PSC 8399 / ARR 9999 → 1 Hz（软件时钟） |
| TIM7 | PSC 83 / ARR 999 → 1 kHz（数码管扫描） |
| USART1 | PA9 TX / PA10 RX，115200 8N1，NVIC 使能 |
| DHT11 | PC13（开漏输出/上拉输入动态切换） |
| 按键 | PE0/PE1/PE2 = 时/分/秒（上拉输入，主循环消抖） |
| 显示 | FSMC NE4（LCD，A6=RS）、NE3（数码管） |
| 下载 | CMSIS-DAP / SWD（PA13/PA14），与串口是两条独立通路 |
