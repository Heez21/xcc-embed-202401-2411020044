#ifndef __APP_H
#define __APP_H

#include "main.h"

/* ===========================================================================
 * 08-10_02_PWM_BreathingLED 用户可改参数
 * 验收时的小范围修改（改呼吸周期 / 闪烁间隔）建议只改本文件的宏，然后重新编译
 * 完整周期 = 2 x (CCR_MAX / step) x tick_ms
 * ======================================================================== */
#define PWM_ARR_PLUS1          800u      /* TIM10 的 ARR+1 */
#define CCR_OFF                0u
#define CCR_MAX                PWM_ARR_PLUS1

#define BLINK_HALF_MS          500u      /* 闪烁翻转间隔：500 ms，完整周期 1 s */
#define BREATH_TICK_MS         5u        /* 呼吸 CCR 更新间隔（基础版本 5 ms） */
#define KEY_DEBOUNCE_MS        20u       /* 连续 20 ms 低/高 确认按下/释放 */

/* 三档呼吸预设：{更新间隔 ms, 步长} */
#define PRESET_2S_TICK         5u
#define PRESET_2S_STEP         4u        /* 2 x (800/4) x 5 ms = 2 s  基础版本 */
#define PRESET_4S_TICK         5u
#define PRESET_4S_STEP         2u        /* 2 x (800/2) x 5 ms = 4 s  改速版本 */
#define PRESET_500MS_TICK      5u
#define PRESET_500MS_STEP      16u       /* 2 x (800/16) x 5 ms = 0.5 s 快速自定义 */

/* 0=基础 2 s，1=改速 4 s，2=自定义 0.5 s。上电默认预设 */
#define BREATH_DEFAULT_PRESET  0u

/* 任务1 固定占空比测试：置 1 后旁路灯效逻辑，每 3 s 自动依次输出
 * CCR1 = 0 / 200 / 400 / 800；测完改回 0 即恢复综合程序 */
#define FIXED_DUTY_TEST        0u

/* 选做：置 1 使能 TIM3_CH1(PA6) PWM 输入捕获（需 PF6->PA6 飞线并共地） */
#define ENABLE_PWM_CAPTURE     0u

typedef enum
{
  MODE_STEADY = 0,   /* 常亮：CCR1 = 800 */
  MODE_BLINK  = 1,   /* 闪烁：每 500 ms 在 0/800 间翻转 */
  MODE_BREATH = 2    /* 呼吸：按预设间隔与步长在 0~800 间往返 */
} app_mode_t;

/* ---------------- 中断与主循环共享变量（volatile 只保证可见性） ----------- */
extern volatile uint8_t  g_evt_k1;       /* K1 候选边沿标志（只写 1 / 临界区清零） */
extern volatile uint8_t  g_evt_k2;
extern volatile uint8_t  g_evt_k3;
extern volatile uint32_t g_app_ms;       /* TIM6 1 ms 应用节拍计数 */
extern volatile uint32_t g_evt_total;    /* 主循环取走的候选事件累计（调试观察用） */
extern volatile uint16_t g_ccr_now;      /* 当前 CCR1 */
extern volatile uint8_t  g_mode_now;     /* 当前模式 0/1/2 */
extern volatile uint8_t  g_preset_now;   /* 当前呼吸预设 0/1/2 */
extern volatile uint8_t  g_paused_now;   /* 呼吸暂停标志 */

extern volatile uint16_t g_fixed_ccr;    /* 固定占空比测试当前 CCR1 */
extern volatile uint8_t  g_fixed_index;  /* 固定占空比测试当前档位 0~3 */

/* 选做输入捕获结果（TIM3 计数时钟 1 MHz，时间单位为 us） */
extern volatile uint32_t g_cap_period_us;
extern volatile uint32_t g_cap_high_us;
extern volatile uint32_t g_cap_freq_hz;
extern volatile uint8_t  g_cap_high_duty_pct;  /* 仪器看到的高电平占空比 */
extern volatile uint8_t  g_cap_eff_duty_pct;   /* LED 有效低电平占空比 */

/* ---------------- 应用层接口 ---------------- */
void APP_Init(void);                     /* main() 初始化末尾调用一次 */
void APP_Loop(void);                     /* 主循环反复调用，非阻塞 */
void APP_On1msTick(void);                /* TIM6 周期回调调用 */
void APP_OnExtiCandidate(uint16_t pin);  /* EXTI 回调调用 */

#endif /* __APP_H */
