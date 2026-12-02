/**
  ******************************************************************************
  * @file    app.c
  * @brief   08-10_02_PWM_BreathingLED 应用层：三种灯效 + 按键消抖 + 调速/暂停 + 输入捕获
  *
  * 程序结构（实验报告"程序职责说明"对应本文件）：
  *   EXTI0/1/2 中断 -> HAL_GPIO_EXTI_Callback -> 只置候选标志
  *   TIM6 1 ms 中断 -> HAL_TIM_PeriodElapsedCallback -> g_app_ms++（只更新时间）
  *   主循环 APP_Loop() -> 短临界区取走标志 -> 1 ms 电平消抖 -> 切换模式 -> 按时间条件更新 CCR1
  *   TIM10 硬件       -> 按 PSC/ARR/CCR1 持续输出 10 kHz PWM，不依赖主循环
  *
  * 约定：TIM10 向上计数 + PWM Mode 1 + 输出极性 Low，LED 低电平点亮，
  *       故"有效（点亮）占空比" = CCR1 / (ARR+1) = CCR1 / 800，CCR1 越大越亮。
  ******************************************************************************
  */
#include "app.h"
#include "tim.h"

/* ======================= 1. 中断与主循环共享变量 ======================= */
volatile uint8_t  g_evt_k1 = 0;
volatile uint8_t  g_evt_k2 = 0;
volatile uint8_t  g_evt_k3 = 0;
volatile uint32_t g_app_ms = 0;
volatile uint32_t g_evt_total = 0;
volatile uint16_t g_ccr_now = CCR_MAX;
volatile uint8_t  g_mode_now = MODE_STEADY;
volatile uint8_t  g_preset_now = BREATH_DEFAULT_PRESET;
volatile uint8_t  g_paused_now = 0;

volatile uint16_t g_fixed_ccr = 0;
volatile uint8_t  g_fixed_index = 0;

volatile uint32_t g_cap_period_us = 0;
volatile uint32_t g_cap_high_us = 0;
volatile uint32_t g_cap_freq_hz = 0;
volatile uint8_t  g_cap_high_duty_pct = 0;
volatile uint8_t  g_cap_eff_duty_pct = 0;

/* ======================= 2. 内部状态与预设表 ======================= */
typedef struct
{
  uint8_t tick_ms;
  uint8_t step;
} breath_preset_t;

/* 完整周期 = 2 * (800 / step) * tick_ms */
static const breath_preset_t s_preset[3] =
{
  { PRESET_2S_TICK,    PRESET_2S_STEP    },   /* 0: 2 s   基础版本 */
  { PRESET_4S_TICK,    PRESET_4S_STEP    },   /* 1: 4 s   改速版本 */
  { PRESET_500MS_TICK, PRESET_500MS_STEP }    /* 2: 0.5 s 自定义快呼吸 */
};

typedef enum
{
  KEY_IDLE = 0,       /* 已释放，等待下一次按下 */
  KEY_HELD = 1        /* 已确认按下，等待释放；此状态不再触发动作 */
} key_state_t;

typedef struct
{
  GPIO_TypeDef *port;
  uint16_t      pin;
  key_state_t   state;
  uint8_t       low_ms;
  uint8_t       high_ms;
  void        (*on_press)(void);
} key_t;

static void APP_OnK1(void);
static void APP_OnK2(void);
static void APP_OnK3(void);

static key_t s_keys[3] =
{
  { K1_GPIO_Port, K1_Pin, KEY_IDLE, 0, 0, APP_OnK1 },
  { K2_GPIO_Port, K2_Pin, KEY_IDLE, 0, 0, APP_OnK2 },
  { K3_GPIO_Port, K3_Pin, KEY_IDLE, 0, 0, APP_OnK3 }
};

static uint32_t s_last_effect_ms = 0;          /* 灯效时间基准 */
static uint32_t s_last_scan_ms   = 0xFFFFFFFFu;/* 保证第一次进入主循环即扫描 */
static int8_t   s_dir            = 1;          /* 呼吸方向：+1 变亮，-1 变暗 */
#if FIXED_DUTY_TEST
static uint32_t s_last_fixed_ms  = 0;
#endif

/* ======================= 3. 短临界区与基础操作 ======================= */
static uint32_t APP_Now(void)
{
  uint32_t t;
  uint32_t pm = __get_PRIMASK();
  __disable_irq();
  t = g_app_ms;
  __set_PRIMASK(pm);
  return t;
}

/* 取走并清零候选标志：读写放在短临界区内，避免与 EXTI 回调交错而丢失事件 */
static void APP_TakeEvents(uint8_t *e1, uint8_t *e2, uint8_t *e3)
{
  uint32_t pm = __get_PRIMASK();
  __disable_irq();
  *e1 = g_evt_k1; g_evt_k1 = 0;
  *e2 = g_evt_k2; g_evt_k2 = 0;
  *e3 = g_evt_k3; g_evt_k3 = 0;
  __set_PRIMASK(pm);
}

static void APP_SetCCR(uint16_t ccr)
{
  if (ccr > CCR_MAX) ccr = CCR_MAX;
  g_ccr_now = ccr;
  /* CCR1 预装载已使能，写入后在下一个更新事件生效，不会产生毛刺 */
  __HAL_TIM_SET_COMPARE(&htim10, TIM_CHANNEL_1, (uint32_t)ccr);
}

/* 切换模式时统一重置亮度、方向、时间基准，保证效果可重复 */
static void APP_EnterMode(app_mode_t m, uint32_t now)
{
  g_mode_now   = (uint8_t)m;
  g_paused_now = 0;
  s_dir        = 1;
  s_last_effect_ms = now;

  switch (m)
  {
    case MODE_STEADY:
      APP_SetCCR(CCR_MAX);                 /* 常亮：100% 有效占空比 */
      break;
    case MODE_BLINK:
      APP_SetCCR(CCR_MAX);                 /* 从"亮"开始，500 ms 后翻转 */
      break;
    case MODE_BREATH:
    default:
      APP_SetCCR(CCR_OFF);                 /* 从"全灭"开始变亮 */
      break;
  }
}

/* ======================= 4. 三个按键动作 ======================= */
static void APP_OnK1(void)                       /* 模式循环：常亮 -> 闪烁 -> 呼吸 -> 常亮 */
{
  APP_EnterMode((app_mode_t)((g_mode_now + 1u) % 3u), APP_Now());
}

static void APP_OnK2(void)                       /* 提高：呼吸调速 2 s -> 4 s -> 0.5 s */
{
  g_preset_now = (uint8_t)((g_preset_now + 1u) % 3u);
  s_last_effect_ms = APP_Now();                /* 立即按新速度计时，不重置亮度与方向 */
}

static void APP_OnK3(void)                       /* 提高：呼吸暂停 / 继续 */
{
  g_paused_now = (uint8_t)(g_paused_now ? 0u : 1u);
  s_last_effect_ms = APP_Now();                /* 恢复时从当前亮度、当前方向继续 */
}

/* ======================= 5. 1 ms 按键消抖状态机 ======================= */
static void APP_KeyScan(void)
{
  uint8_t e[3];
  uint8_t i;

  APP_TakeEvents(&e[0], &e[1], &e[2]);

  for (i = 0; i < 3; i++)
  {
    key_t *k = &s_keys[i];
    GPIO_PinState lv = HAL_GPIO_ReadPin(k->port, k->pin);

    /* 候选事件只做统计：单个标志表示"有候选边沿"，不能记录次数，
       也不参与消抖计数，避免抖动期多次边沿把计数器反复清零 */
    if (e[i] != 0u) { g_evt_total++; }

    if (k->state == KEY_IDLE)
    {
      /* 连续 20 ms 低电平 -> 确认一次按下 */
      if (lv == GPIO_PIN_RESET) { if (k->low_ms < 250u) k->low_ms++; }
      else                      { k->low_ms = 0; }

      if (k->low_ms >= KEY_DEBOUNCE_MS)
      {
        k->low_ms  = 0;
        k->high_ms = 0;
        k->state   = KEY_HELD;
        k->on_press();                         /* 一次按下只触发一次 */
      }
    }
    else  /* KEY_HELD：按住期间不再触发；连续 20 ms 高电平才允许下一次按下 */
    {
      if (lv == GPIO_PIN_SET) { if (k->high_ms < 250u) k->high_ms++; }
      else                    { k->high_ms = 0; }

      if (k->high_ms >= KEY_DEBOUNCE_MS)
      {
        k->high_ms = 0;
        k->low_ms  = 0;
        k->state   = KEY_IDLE;
      }
    }
  }
}

/* ======================= 6. 灯效（全部按时间条件，无阻塞延时） ======================= */
static void APP_Effect(uint32_t now)
{
  switch ((app_mode_t)g_mode_now)
  {
    case MODE_STEADY:
      /* 常亮：CCR1 保持 800，主循环不做任何写操作 */
      break;

    case MODE_BLINK:
      if ((uint32_t)(now - s_last_effect_ms) >= BLINK_HALF_MS)
      {
        s_last_effect_ms += BLINK_HALF_MS;
        if ((uint32_t)(now - s_last_effect_ms) > BLINK_HALF_MS)
          s_last_effect_ms = now;              /* 落后过多时重新对齐，不追赶 */
        APP_SetCCR((g_ccr_now == CCR_MAX) ? CCR_OFF : CCR_MAX);
      }
      break;

    case MODE_BREATH:
    default:
    {
      uint32_t tick = (uint32_t)s_preset[g_preset_now].tick_ms;
      uint32_t step = (uint32_t)s_preset[g_preset_now].step;

      if ((uint32_t)(now - s_last_effect_ms) >= tick)
      {
        s_last_effect_ms += tick;
        if ((uint32_t)(now - s_last_effect_ms) > tick)
          s_last_effect_ms = now;

        if (g_paused_now != 0u) { break; }    /* 暂停：保持当前亮度 */

        {
          int32_t v = (int32_t)g_ccr_now + (s_dir > 0 ? (int32_t)step : -(int32_t)step);
          if (v >= (int32_t)CCR_MAX) { v = (int32_t)CCR_MAX; s_dir = -1; }
          else if (v <= 0)          { v = 0;                 s_dir =  1; }
          APP_SetCCR((uint16_t)v);
        }
      }
      break;
    }
  }
}

#if FIXED_DUTY_TEST
/* 任务1：旁路灯效逻辑，每 3 s 自动依次输出 0 / 200 / 400 / 800。
   也可在调试器 Watch 窗口直接改 g_fixed_index 手动选档。 */
static void APP_FixedDuty(uint32_t now)
{
  static const uint16_t tbl[4] = { 0u, 200u, 400u, 800u };

  if ((uint32_t)(now - s_last_fixed_ms) >= 3000u)
  {
    s_last_fixed_ms += 3000u;
    if ((uint32_t)(now - s_last_fixed_ms) > 3000u) s_last_fixed_ms = now;
    g_fixed_index = (uint8_t)((g_fixed_index + 1u) % 4u);
  }
  g_fixed_ccr = tbl[g_fixed_index];
  APP_SetCCR(g_fixed_ccr);
}
#endif

/* ======================= 7. 应用层对外接口 ======================= */
void APP_Init(void)
{
  if (HAL_TIM_Base_Start_IT(&htim6) != HAL_OK)              { Error_Handler(); }
  if (HAL_TIM_PWM_Start(&htim10, TIM_CHANNEL_1) != HAL_OK)  { Error_Handler(); }

#if ENABLE_PWM_CAPTURE
  if (HAL_TIM_IC_Start_IT(&htim3, TIM_CHANNEL_1) != HAL_OK) { Error_Handler(); }
  if (HAL_TIM_IC_Start(&htim3, TIM_CHANNEL_2) != HAL_OK)    { Error_Handler(); }
#endif

  APP_EnterMode(MODE_STEADY, APP_Now());                    /* 上电默认常亮 */
}

void APP_Loop(void)
{
  uint32_t now = APP_Now();

  if (now != s_last_scan_ms)        /* 每个 1 ms 节拍只采样一次 */
  {
    s_last_scan_ms = now;
    APP_KeyScan();
  }

#if FIXED_DUTY_TEST
  APP_FixedDuty(now);               /* 固定占空比测试：旁路灯效 */
#else
  APP_Effect(now);                  /* 综合程序：三种灯效 */
#endif
}

void APP_On1msTick(void)             { g_app_ms++; }

void APP_OnExtiCandidate(uint16_t pin)
{
  /* 回调只做"纯写 1"，不做读-改-写，也不调用延时或灯效 */
  if      (pin == K1_Pin) { g_evt_k1 = 1; }
  else if (pin == K2_Pin) { g_evt_k2 = 1; }
  else if (pin == K3_Pin) { g_evt_k3 = 1; }
}

/* ======================= 8. HAL 回调（全工程仅此一份） ======================= */
void HAL_GPIO_EXTI_Callback(uint16_t GPIO_Pin)
{
  APP_OnExtiCandidate(GPIO_Pin);
}

void HAL_TIM_PeriodElapsedCallback(TIM_HandleTypeDef *htim)
{
  if (htim->Instance == TIM6)
  {
    APP_On1msTick();               /* 只更新时间计数，业务留给主循环 */
  }
}

#if ENABLE_PWM_CAPTURE
/* 选做：TIM3 PWM 输入模式，CH1 上升沿=周期，CH2 下降沿=高电平宽度 */
void HAL_TIM_IC_CaptureCallback(TIM_HandleTypeDef *htim)
{
  if ((htim->Instance == TIM3) && (htim->Channel == HAL_TIM_ACTIVE_CHANNEL_1))
  {
    uint32_t period = HAL_TIM_ReadCapturedValue(htim, TIM_CHANNEL_1);
    uint32_t high   = HAL_TIM_ReadCapturedValue(htim, TIM_CHANNEL_2);

    if (period != 0u)
    {
      uint32_t high_pct = (high * 100u) / period;
      g_cap_period_us      = period;                 /* 1 MHz 计数，单位 us */
      g_cap_high_us        = high;
      g_cap_freq_hz        = 1000000u / period;
      g_cap_high_duty_pct  = (uint8_t)high_pct;     /* 仪器/示波器的高电平占空比 */
      g_cap_eff_duty_pct   = (uint8_t)(100u - high_pct); /* LED 有效低电平占空比 */
    }
  }
}
#endif
