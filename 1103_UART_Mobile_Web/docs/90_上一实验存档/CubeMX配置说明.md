# STM32CubeMX 配置说明

工程文件：`DHT11_Web.ioc`　芯片：**STM32F407ZETx**（`Mcu.Name=STM32F407Z(E-G)Tx`，LQFP144）

---

## 0. 先说结论：用第 11 章的 .ioc，不要从零新建

本实验有 FSMC 双存储区（NE3 数码管 / NE4 LCD）的读写时序参数，从零点一遍极容易把 LCD 时序配错，症状是白屏或花屏，而且很难反查。所以：

- 起点是第 11 章 `1101 USARTLCD` 的 `Template.ioc`，复制为 `DHT11_Web.ioc`；
- 本工程只在它上面**加了 PC13（DHT11）+ EXTI15_10 中断**，其余全部保持原值。

如果你确实要新建工程，`File → New Project → MCU Selector` 里搜 `STM32F407ZET`，选 **STM32F407ZETx**，然后按下面第 2 节的表逐项配，但 FSMC 那两页必须照抄原 `.ioc` 的每一个时序数字。

---

## 1. 打开与迁移

1. CubeMX → `File → Open Project` → 选 `DHT11_Web.ioc`。
2. 若提示 `Migrate`（旧版本工程迁移）：**先整个目录备份**，允许迁移，并在报告里记录迁移前后版本号（本工程 `.ioc` 记录的是 `MxCube.Version=6.18.1`）。
3. 迁移完成后不要急着点 `GENERATE CODE`（见第 4 节）。

---

## 2. Pinout & Configuration 逐页核对

### 2.1 System Core

| 项目 | 应设为 | 本工程值 |
|---|---|---|
| RCC → HSE | Crystal/Ceramic Resonator | 已选（`PH0/PH1` = RCC_OSC_IN/OUT） |
| RCC → LSE | Disable | 未启用（基础版不用 RTC） |
| SYS → Debug | **Serial Wire** | PA13/PA14 = SWDIO/SWCLK，保留 CMSIS-DAP 下载 |
| SYS → Timebase | SysTick | `VP_SYS_VS_Systick` |

### 2.2 GPIO

| 引脚 | 模式 | 用途 |
|---|---|---|
| PE0 / PE1 / PE2 | Input + Pull-up，EXTI 下降沿 | 调时 / 分 / 秒（消抖在主循环做，中断里不延时） |
| PC13 | **GPIO_EXTI13，Pull-up，Rising/Falling** | 板载 DHT11 的 DQ（`GPXTI13`） |

> PC13 在 CubeMX 里是 `GPIO_EXTI13`，不能同时分给 RTC/Tamper/输出。实际的方向切换（开漏输出 / 输入）由 `dht11.c` 在运行时完成，CubeMX 只负责开时钟和挂中断。

### 2.3 Connectivity → USART1

| 参数 | 值 |
|---|---|
| Mode | Asynchronous（`VM_ASYNC`） |
| 引脚 | PA9 = TX，PA10 = RX |
| Baud Rate | 115200 |
| Word Length / Parity / Stop | 8 Bits / None / 1 |
| Hardware Flow Control | None |
| Over Sampling | 16 |
| NVIC | ☑ USART1 global interrupt，抢占优先级 **5** |

### 2.4 Timers

| 定时器 | Prescaler | Counter Period | 结果 | NVIC |
|---|---|---|---|---|
| TIM6 | 8399 | 9999 | 84MHz/(8400×10000) = **1 Hz** | ☑ TIM6 global，优先级 0 |
| TIM7 | 83 | 999 | 84MHz/(84×1000) = **1 kHz** | ☑ TIM7 global，优先级 **6** |

> 这两个数字决定了钟走得准不准。`APB1=42MHz` 时定时器时钟是 **84MHz**（×2），别按 42MHz 去算。

### 2.5 FSMC（只核对，不要改数字）

| 存储区 | 片选 | 用途 | 地址 |
|---|---|---|---|
| NE3 | PG10 | 数码管锁存 | `0x68000000` |
| NE4 + A6 | PG12 / PF12 | ILI9341 LCD，A6 作 RS | `0x6C000000 + 0x7E` |

关键时序（照抄即可）：`DataSetupTime3=15`、`ExtendedDataSetupTime3=15`（NE3）；`DataSetupTime4=60`、`ExtendedAddressSetupTime4=3`、`ExtendedDataSetupTime4=8`（NE4）。

### 2.6 NVIC 优先级一览

| 中断 | 抢占优先级 | 说明 |
|---|---|---|
| TIM6_DAC | 0 | 1Hz 进位，最短 |
| EXTI line15:10 | 1 | 只测脉宽 |
| USART1 | 5 | 只入队 |
| TIM7 | 6 | 数码管扫描 |
| EXTI line1 / line2 | 7 | 按键（本工程按键在主循环轮询） |

优先级组：`NVIC_PRIORITYGROUP_4`（4 位抢占，无子优先级）。

### 2.7 Clock Configuration

```
HSE 8 MHz → /M=4 → 2 MHz → ×N=168 → 336 MHz → /P=2 → SYSCLK 168 MHz
                                          → /Q=4 → 84 MHz（本实验不用）
AHB /1 = 168 MHz   APB1 /4 = 42 MHz（定时器 84 MHz）   APB2 /2 = 84 MHz
```

配完在 Clock 页底部确认 `TIM6/TIM7 clocks = 84 MHz`。若这里显示 42MHz 或 168MHz，钟一定走不准。

### 2.8 Project Manager

| 项目 | 值 |
|---|---|
| Project Name | `DHT11_Web` |
| Toolchain/IDE | **MDK-ARM**（Min Version V5，本机 5.21a） |
| Code Generator | ☑ Copy only necessary library files；☑ Keep User Code when re-generating |

---

## 3. 本工程相对第 11 章的唯一改动

在 `.ioc` 里新增了 6 行（其余引脚、时序、时钟全部未动）：

```
PC13.GPIOParameters=GPIO_PuPd,GPIO_ModeDefaultEXTI,GPIO_Speed
PC13.GPIO_ModeDefaultEXTI=GPIO_MODE_IT_RISING_FALLING
PC13.GPIO_PuPd=GPIO_PULLUP
PC13.GPIO_Speed=GPIO_SPEED_FREQ_LOW
PC13.Signal=GPXTI13
NVIC.EXTI15_10_IRQn=true:1:0:true:false:true:true:true:true
```

对应代码里 `stm32f4xx_it.c` 的 `EXTI15_10_IRQHandler()`。

---

## 4. 生成代码前必读（会覆盖文件）

`GENERATE CODE` 会重写 `Core/` 下的文件。有 **3 个文件是老师提供、不能丢的**：

1. `Core/Src/lcd.c`
2. `Core/Inc/lcd.h`
3. `Core/Inc/lcdfont.h`（中文字模，GBK 字节索引，别"顺手修复"成 UTF-8）

它们不在 CubeMX 的管理范围内，但重新生成时如果路径清理不干净，可能被删掉或覆盖。操作流程：

1. 先把这 3 个文件复制到工程外备份；
2. 生成；
3. 把备份放回去；
4. **在 Keil 里检查文件分组**：`app.c`、`dht11.c` 是否还在 `Application/User/Core` 组里（CubeMX 重写 `.uvprojx` 时会丢失自定义文件，需要 `Add Existing Files` 加回来）；
5. 检查 `main.c` 的 `USER CODE` 区、`stm32f4xx_it.c` 的 `EXTI15_10_IRQHandler` 是否还在（有 `BEGIN/END` 标记的会保留，标记外的会被覆盖）。

**本工程已经生成并手工整合完毕，正常流程下不需要再点 GENERATE CODE。** 只有在改了外设配置时才需要，改完按上面 5 步回归。

---

## 5. 配完自检（30 秒）

- Pinout 视图：PC13 标成绿色 `GPXTI13`，PA9/PA10 标成 `USART1_TX/RX`；
- Clock 页：SYSCLK 168、APB1 42、APB2 84、TIM6/TIM7 84；
- NVIC 页：USART1、TIM6、TIM7、EXTI line1/2、EXTI line15:10 五个都打勾；
- 工程目录里有 `MDK-ARM/DHT11_Web.uvprojx`，`BROWSE` 一下即可进第 2 步。
