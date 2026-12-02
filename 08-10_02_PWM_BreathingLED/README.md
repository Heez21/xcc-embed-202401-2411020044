# 08-10_02_PWM_BreathingLED

STM32F407ZET6 + STM32CubeMX + Keil MDK5（HAL，STM32Cube FW_F4 V1.28.3）PWM 呼吸灯实验工程。

## 硬件

- K1 = PE0（EXTI0 下降沿、上拉、按下低电平）；K2 = PE1，K3 = PE2
- P8 的 2、3 脚短接；软件把 PE4/PE5/PE6 输出低电平以兼容"矩阵/独立"跳线
- L7 = PF6 = AF3_TIM10_CH1，LED 低电平点亮；其余 LED 置高熄灭
- TIM6 1 ms 应用节拍（84 MHz，PSC=83，ARR=999）
- TIM10 10 kHz PWM（168 MHz，PSC=20，ARR=799，PWM1 + Low 极性，CCR1 预装载）

## 功能

| 按键 | 功能 |
| --- | --- |
| K1 | 常亮 → 闪烁 → 呼吸 → 常亮；20 ms 消抖，按住只切换一次 |
| K2 | 呼吸调速：2 s → 4 s → 0.5 s |
| K3 | 呼吸暂停 / 继续（保持当前亮度，恢复方向不变） |

- 常亮：CCR1=800；闪烁：500 ms 翻转（完整周期 1 s）；呼吸：5 ms 更新，步长 4/2/16
- 全部灯效非阻塞，主循环 `APP_Loop()` 及时服务按键
- EXTI 回调只置标志，TIM6 回调只加计数，业务在主循环

## 参数与版本（只改 `Core/Inc/app.h`）

| 宏 | 默认 | 说明 |
| --- | --- | --- |
| `BREATH_DEFAULT_PRESET` | 0 | 0=2 s 基础；1=4 s 改速；2=0.5 s 自定义 |
| `FIXED_DUTY_TEST` | 0 | 置 1 旁路灯效，自动循环 CCR1=0/200/400/800 |
| `ENABLE_PWM_CAPTURE` | 0 | 置 1 启用 TIM3_CH1(PA6) 输入捕获；需 PF6→PA6 飞线共地 |
| `BLINK_HALF_MS` | 500 | 闪烁翻转间隔 |
| `PRESET_*_TICK` / `PRESET_*_STEP` | 5 ms / 4,2,16 | 呼吸更新间隔与步长，完整周期 = 2×(800/step)×tick |

## 编译

Keil 打开 `MDK-ARM/08-10_02_PWM_BreathingLED.uvprojx` → 器件 STM32F407ZETx → 调试器 CMSIS-DAP / SWD → Rebuild → Load。
`Drivers/` 已含必要 HAL/CMSIS 源码，无需重新生成代码。若 `TEMP/TMP` 指向 `C:\WINDOWS\TEMP` 导致 `#564` 错误，请改为用户可写目录后重启 Keil。

## 文件职责

`main.c` 时钟与主循环 · `tim.c` TIM6/TIM10/TIM3 初始化与 MSP · `gpio.c` 按键/LED GPIO · `app.c` 灯效、消抖、回调、输入捕获 · `stm32f4xx_it.c` 中断向量派发。
