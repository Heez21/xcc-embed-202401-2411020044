# Keil µVision 编译与下载说明

工程文件：**`MDK-ARM/DHT11_Web.uvprojx`**（双击打开，不要用 CubeIDE 打开）

环境：MDK 5.x（本机 5.21a）+ `Keil.STM32F4xx_DFP` 器件包 + CMSIS-DAP 下载器

---

## 1. 打开后先看这 3 处

| 位置 | 应该是 | 本工程状态 |
|---|---|---|
| Project 窗口 `Application/User/Core` | 含 `app.c`、`dht11.c`、`main.c`、`lcd.c`、`gpio.c`、`fsmc.c`、`tim.c`、`usart.c`、`stm32f4xx_it.c`、`stm32f4xx_hal_msp.c` | 已加入 |
| `Application/MDK-ARM` | 只有 `startup_stm32f407xx.s` 一份 | 已就绪 |
| `Drivers/STM32F4xx_HAL_Driver` | 每个 HAL 源文件只出现一次 | 已就绪 |

如果 `app.c`/`dht11.c` 前面有灰色小图标或名字旁写着 `<not found>`，右键分组 → `Add Existing Files` → 选 `Core/Src/app.c`、`Core/Src/dht11.c`。

---

## 2. Options for Target（Alt+F7）逐页确认

### 2.1 Target 页

| 项 | 值 | 说明 |
|---|---|---|
| ARM Compiler | 本机已装版本（当前工程按 **AC5** 配置） | 见第 5 节切 AC6 |
| 勾选 Use MicroLIB | 不勾 | 本工程不用 `%f` 打印，标准库足够 |
| Xtal | 8.0 | 只影响仿真 |
| Read/Only Memory | IROM1 `0x08000000`，Size `0x80000` | 512KB |
| Read/Write Memory | IRAM1 `0x20000000`，Size `0x20000` | 128KB |

### 2.2 C/C++ 页

| 项 | 值 |
|---|---|
| Define | `USE_HAL_DRIVER,STM32F407xx` |
| Include Paths | `../Core/Inc`；`../Drivers/STM32F4xx_HAL_Driver/Inc`；`.../Inc/Legacy`；`../Drivers/CMSIS/Device/ST/STM32F4xx/Include`；`../Drivers/CMSIS/Include` |
| Optimization | `-O1`（调试期想单步看变量可改 `-O0`） |
| C 标准 | ☑ C99（`uC99=1`） |

### 2.3 Output 页

☑ **Create HEX File**（提交要 HEX，输出在 `MDK-ARM/DHT11_Web/DHT11_Web.hex`）

### 2.4 Debug 页

| 项 | 值 |
|---|---|
| Use | **CMSIS-DAP Debugger** |
| Settings → Debug | Port = **SW**，Max Clock 先 **1 MHz** |
| Settings → 左侧 | 能识别到 `ARM CoreSight SW-DP` |
| Settings → Flash Download | ☑ Reset and Run；Algorithm = **STM32F4xx 512KB**，起始 `0x08000000` |

> 本工程的 `DHT11_Web.uvoptx` 已经存好 CMSIS-DAP + `STM32F4xx_512.FLM` 的配置，一般打开就能下载。

### 2.5 Utilities 页

`Use Target Driver for Flash Programming`（与 Debug 同一驱动），不要选 ULINK/ST-Link。

---

## 3. 编译与下载

1. **F7** 编译。期望结果：`0 Error(s), 0 Warning(s)`，输出类似
   `Program Size: Code=55824 RO-data=... RW-data=... ZI-data=...`
2. **F8** 下载。成功日志应包含 `Erase Done`、`Programming Done`、`Verify OK`、`Application running ...`。
3. 下载后**必须让程序跑起来**：如果停在 `main` 断点或没勾 Reset and Run，会表现为"屏幕不刷新、串口不回 ACK"。
4. 独立运行验收（T10）：`Ctrl+F5` 进调试再 `Stop`/退出，然后按板上复位键，屏幕应重新出现画面并继续走时。

---

## 4. 调试时看什么

在 Watch 窗口加这几个（都在 `app.c` / `dht11.c` 里）：

| 变量 | 含义 | 正常表现 |
|---|---|---|
| `s_bytes` | 中断收到的字节数 | 发 7 字节 → +7 |
| `s_frames_ok` | 通过校验的完整包 | 合法包 +1 |
| `s_frames_bad` | 被拒绝的完整包 | 非法包 +1 |
| `s_ack` | 当前应答计数 | 每字节 +1，255 后回 0 |
| `s_overflows` | 队列溢出 | 应为 0 |
| `DHT11.successes` / `DHT11.failures` | 采集成功/失败次数 | 成功每 ~2.1s +1 |
| `DHT11.status` | 0 正常 / 1 超时 / 2 脉宽越界 / 3 求和不符 | 正常为 0 |
| `DHT11.bit_us[0..39]` | 40 位高电平宽度（us） | 26 左右是 0，70 左右是 1 |

**"有 7 个 ACK 但日期没变"** → 先看 `s_frames_ok` 有没有涨：
涨了 = 校验通过但显示没刷（查 `DrawDate`）；不涨 = 包内容非法或分组错位（复位重试）。

**调试断点会让 DHT11 超时**：CPU 暂停时单总线时序被打断，`failures+1`、`status=1` 是预期现象；恢复运行后下一周期会自己好。独立运行下 `failures` 持续增长才是真故障。

---

## 5. 如果要切换到 ARM Compiler 6

手册要求路线 B 用 AC6，但本机装的是 MDK 5.21a（只带 AC5），所以工程按 AC5 交付。切换步骤：

1. `Options for Target → Target → ARM Compiler` 选 `Use default compiler version 6`；
2. 全工程 **Rebuild**（F7 按 Shift 或 `Project → Rebuild all target files`）；
3. 代码本身没有 AC5 专属语法，切过去不需要改源码；
4. 若下拉框里没有 version 6，说明本机没装 AC6，需先装 ARM Compiler 6（或由老师统一环境），不要硬改工程名。

---

## 6. 常见报错对照

| 报错/现象 | 原因与处理 |
|---|---|
| `error: #5: cannot open source input file "xxx.h"` | Include Paths 少了某条，按 2.2 补全 |
| `L6200E: Symbol main multiply defined` | 工程里有两份 `main.c`（GCC 那份也在），删掉多余引用 |
| `L6200E: Symbol HAL_UART_RxCpltCallback multiply defined` | `main.c` 里还留着第 11 章的旧回调，删掉（现在只在 `app.c` 定义） |
| `L6200E: Symbol HAL_TIM_PeriodElapsedCallback` | 出现了两份定时器回调，只保留 `main.c` 那一份 |
| `Error: C9555E: Failed to check out a license` | 工具链没授权/装错版本，找老师，不要改工程 |
| `No Cortex-M SW Device Found` / `Cannot access target` | SWD 跳线、1MHz 降速、别用 OpenOCD/CubeProgrammer 同时占用下载器 |
| `Programming error @ 0x08000000` | Flash 算法没选 `STM32F4xx 512KB`，或芯片被读保护 |
| 能下载但不运行 | 没勾 Reset and Run，或程序停在断点；按板上复位键验证 |
| 中文注释显示成乱码 | 源文件是 GBK 编码，Keil `Edit → Configuration → Encoding` 选 `Chinese GB2312` |
| 编译通过但 LCD 白屏 | FSMC 时序被改过（对比 `.ioc`），或 `lcd.c` 被 CubeMX 覆盖 |
| 钟走快/走慢 | 时钟不是 168MHz（PLL 或 HSE 被改），或 TIM6 的 PSC/ARR 被改 |

---

## 7. 提交物检查

- [ ] `MDK-ARM/DHT11_Web/DHT11_Web.hex`（编译后自动生成）
- [ ] 整个工程目录：`Core`、`Drivers`、`MDK-ARM`、`DHT11_Web.ioc`
- [ ] 不能只交 `main.c`
- [ ] `app.c` / `dht11.c` 顶部有注释说明职责与修改点
