/**
  ******************************************************************************
  * @file    app.c
  * @brief   业务层：软件时钟 + 按键 + LCD 界面 + DHT11 调度 + 协议处理
  *
  * 分工（也是报告的评分点）：
  *   TIM6 1Hz   -> App_ClockTick()   秒进位（基础版日期不跨日，没有 RTC）
  *   TIM7 1kHz  -> App_SegScan()     数码管动态扫描
  *   USART1 IRQ -> App_RxByte()      只把字节塞进环形队列，别的什么都不做
  *   主循环     -> App_Loop()        取字节、解析、采样、刷屏、按键
  *
  * 采样节奏由本文件决定：上电等 2100ms，之后每 2100ms 读一次 DHT11，
  * 读到就发 ENV，失败就发 ERR。电脑无论开不开、网页刷不刷，节奏都不变。
  ******************************************************************************
  */
#include <stdio.h>
#include <string.h>

#include "main.h"
#include "app.h"
#include "bsp_lcd.h"
#include "bsp_seg.h"
#include "dht11.h"
#include "proto.h"

/* ---------------- 采样周期（与上一实验一致） ---------------- */
#define SAMPLE_PERIOD_MS   2100u

/* ---------------- 接收环形队列 ---------------- */
#define RXQ_SIZE  128u

static volatile uint8_t  s_q[RXQ_SIZE];
static volatile uint16_t s_q_head;      /* 中断写 */
static volatile uint16_t s_q_tail;      /* 主循环写 */

/* ---------------- 软件时钟 ---------------- */
static proto_cal_t s_clock = {26u, 1u, 1u, 0u, 0u, 0u};   /* 2026-01-01 00:00:00 */
static uint8_t     s_weekday = 4u;                        /* 周四 */

/* ---------------- 刷新脏标志 ---------------- */
static volatile uint8_t s_dirty_time = 1u;
static volatile uint8_t s_dirty_date = 1u;
static volatile uint8_t s_dirty_env  = 1u;
static volatile uint8_t s_dirty_link = 1u;

/* ---------------- 上报与采样 ---------------- */
static uint32_t s_seq;
static uint32_t s_next_sample_ms;

/* ---------------- 按键消抖 ---------------- */
typedef struct
{
    uint16_t pin;
    uint8_t  stable;        /* 已稳定的电平，1 = 松开 */
    uint8_t  last;
    uint32_t change_ms;
} key_t;

static key_t s_keys[3] =
{
    {KEY_H_PIN, 1u, 1u, 0u},
    {KEY_M_PIN, 1u, 1u, 0u},
    {KEY_S_PIN, 1u, 1u, 0u}
};

/* ---------------- 屏幕上的"上一次显示值"，用于减少重绘 ---------------- */
static uint8_t  s_lcd_h = 0xFFu, s_lcd_m = 0xFFu, s_lcd_s = 0xFFu;

/* ==========================================================================
 * 时间工具
 * ========================================================================*/
static void App_FixClock(proto_cal_t *c)
{
    if (c->year > 99u)   { c->year = 99u;  }
    if (c->month < 1u)   { c->month = 1u;  }
    if (c->month > 12u)  { c->month = 12u; }
    if (c->day < 1u)     { c->day = 1u;    }
    if (c->day > 31u)    { c->day = 31u;   }
    if (c->hour > 23u)   { c->hour = 0u;   }
    if (c->min > 59u)    { c->min = 0u;    }
    if (c->sec > 59u)    { c->sec = 0u;    }
}

/* ==========================================================================
 * 界面
 * ========================================================================*/
static void App_DrawStaticFrame(void)
{
    Lcd_Clear(LCD_DARK);

    Lcd_Text(8u, 8u, "TIME", 2u, LCD_GRAY, LCD_DARK);
    Lcd_Text(8u, 168u, "LINK", 2u, LCD_GRAY, LCD_DARK);
    Lcd_Text(8u, 200u, "DHT11", 2u, LCD_GRAY, LCD_DARK);
}

static void App_DrawTime(void)
{
    char buf[10];

    (void)sprintf(buf, "%02u:%02u:%02u",
                  (unsigned)s_clock.hour, (unsigned)s_clock.min, (unsigned)s_clock.sec);
    Lcd_Text((uint16_t)((LCD_W - Lcd_TextW(buf, 6u)) / 2u), 28u, buf, 6u,
             LCD_CYAN, LCD_DARK);
}

static void App_DrawDate(void)
{
    static const char *const k_wd[7] =
    {
        "MON", "TUE", "WED", "THU", "FRI", "SAT", "SUN"
    };
    char buf[24];
    uint8_t wd = (s_weekday >= 1u && s_weekday <= 7u) ? s_weekday : 1u;

    (void)sprintf(buf, "%04u-%02u-%02u %s",
                  (unsigned)(2000u + s_clock.year), (unsigned)s_clock.month,
                  (unsigned)s_clock.day, k_wd[wd - 1u]);
    Lcd_Text(8u, 78u, buf, 3u, LCD_WHITE, LCD_DARK);
}

static void App_DrawEnv(void)
{
    char buf[24];
    int16_t  t10 = Dht_Temp10();
    uint16_t h10 = Dht_Humi10();

    if (g_dht.valid == 0u)
    {
        Lcd_Text(8u, 110u, "TEMP --.- C   ", 3u, LCD_YELLOW, LCD_DARK);
        Lcd_Text(8u, 138u, "HUMI --.- %RH ", 3u, LCD_YELLOW, LCD_DARK);
        return;
    }

    (void)sprintf(buf, "TEMP %s%d.%d C  ",
                  (t10 < 0) ? "-" : "", (int)((t10 < 0 ? -t10 : t10) / 10),
                  (int)((t10 < 0 ? -t10 : t10) % 10));
    Lcd_Text(8u, 110u, buf, 3u, LCD_WHITE, LCD_DARK);

    (void)sprintf(buf, "HUMI %u.%u %%RH ",
                  (unsigned)(h10 / 10u), (unsigned)(h10 % 10u));
    Lcd_Text(8u, 138u, buf, 3u, LCD_WHITE, LCD_DARK);
}

static void App_DrawLink(void)
{
    char buf[20];
    uint8_t link = (g_dht.last_err == DHT_ERR_NONE) ? 1u : 0u;

    if (link != 0u)
    {
        Lcd_Text(88u, 168u, "OK      ", 2u, LCD_GREEN, LCD_DARK);
    }
    else
    {
        Lcd_Text(88u, 168u, "SENSOR ERR", 2u, LCD_RED, LCD_DARK);
    }

    (void)sprintf(buf, "OK %lu  ERR %lu   ",
                  (unsigned long)g_dht.ok_count, (unsigned long)g_dht.err_count);
    Lcd_Text(88u, 200u, buf, 2u, LCD_GRAY, LCD_DARK);
}

static void App_RefreshUi(void)
{
    if (s_dirty_time != 0u)
    {
        s_dirty_time = 0u;
        App_DrawTime();
    }
    if (s_dirty_date != 0u)
    {
        s_dirty_date = 0u;
        App_DrawDate();
    }
    if (s_dirty_env != 0u)
    {
        s_dirty_env = 0u;
        App_DrawEnv();
    }
    if (s_dirty_link != 0u)
    {
        s_dirty_link = 0u;
        App_DrawLink();
    }
}

/* ==========================================================================
 * 上报
 * ========================================================================*/
static const char *App_ErrCode(uint8_t err)
{
    if (err == DHT_ERR_TIMEOUT) { return "TOUT";  }
    if (err == DHT_ERR_WIDTH)   { return "WIDTH"; }
    return "SUM";
}

static void App_TrySample(void)
{
    uint32_t now = HAL_GetTick();

    if ((int32_t)(now - s_next_sample_ms) < 0)
    {
        return;
    }
    s_next_sample_ms = now + SAMPLE_PERIOD_MS;

    if (Dht_Read() != 0u)
    {
        s_seq++;
        Proto_SendEnv(s_seq, Dht_Temp10(), Dht_Humi10(), &s_clock);
    }
    else
    {
        Proto_SendErr(App_ErrCode(g_dht.last_err), g_dht.err_count, &s_clock);
    }

    s_dirty_env  = 1u;
    s_dirty_link = 1u;
}

/* ==========================================================================
 * 串口
 * ========================================================================*/
void App_RxByte(uint8_t byte)
{
    uint16_t next = (uint16_t)((s_q_head + 1u) % RXQ_SIZE);

    if (next != s_q_tail)                 /* 满了就丢，不覆盖旧数据 */
    {
        s_q[s_q_head] = byte;
        s_q_head = next;
    }
}

static void App_ApplyTime(const proto_cal_t *c)
{
    s_clock = *c;
    App_FixClock(&s_clock);
    s_weekday = Proto_WeekdayOf(&s_clock);

    s_dirty_time = 1u;
    s_dirty_date = 1u;
}

static void App_HandleUart(void)
{
    proto_cal_t cal;
    char        text[PROTO_TEXT_MAX];
    proto_ev_t  ev;

    while (s_q_tail != s_q_head)
    {
        uint8_t byte = s_q[s_q_tail];

        s_q_tail = (uint16_t)((s_q_tail + 1u) % RXQ_SIZE);

        ev = Proto_Feed(byte, &cal, text, (uint8_t)sizeof(text));

        if (ev == PROTO_EV_TIME_OK)
        {
            App_ApplyTime(&cal);
            Proto_SendTimeOk(&s_clock);        /* 回读改完后的时间 */
        }
        else if (ev == PROTO_EV_TIME_REJ_RANGE)
        {
            Proto_SendTimeRej("RANGE");
        }
        else if (ev == PROTO_EV_TIME_REJ_SUM)
        {
            Proto_SendTimeRej("SUM");
        }
        else if (ev == PROTO_EV_TEXT)
        {
            if (strcmp(text, "@PING") == 0)
            {
                Proto_SendAck("PONG", 0);
            }
            else if (strcmp(text, "@VER") == 0)
            {
                Proto_SendAck("VER", PROTO_VER);
            }
            else
            {
                Proto_SendAck("UNKNOWN", text);
            }
        }
        else
        {
            /* 普通字节，继续 */
        }
    }
}

/* ==========================================================================
 * 按键
 * ========================================================================*/
static void App_HandleKeys(void)
{
    uint8_t  i;
    uint8_t  level;
    uint32_t now = HAL_GetTick();

    for (i = 0u; i < 3u; i++)
    {
        level = (HAL_GPIO_ReadPin(KEY_PORT, s_keys[i].pin) == GPIO_PIN_SET) ? 1u : 0u;

        if (level != s_keys[i].last)
        {
            s_keys[i].last      = level;
            s_keys[i].change_ms = now;
        }
        else if ((level != s_keys[i].stable) && ((now - s_keys[i].change_ms) >= 20u))
        {
            s_keys[i].stable = level;

            if ((level == 0u) && (s_keys[i].stable == 0u))     /* 按下沿 */
            {
                if (i == 0u)
                {
                    s_clock.hour = (uint8_t)((s_clock.hour + 1u) % 24u);
                }
                else if (i == 1u)
                {
                    s_clock.min = (uint8_t)((s_clock.min + 1u) % 60u);
                }
                else
                {
                    s_clock.sec = 0u;                          /* 秒：清零最实用 */
                }
                s_dirty_time = 1u;
            }
        }
        else
        {
            /* 抖动中，等 */
        }
    }
}

/* ==========================================================================
 * 中断入口
 * ========================================================================*/
void App_ClockTick(void)
{
    s_clock.sec++;
    if (s_clock.sec >= 60u)
    {
        s_clock.sec = 0u;
        s_clock.min++;
        if (s_clock.min >= 60u)
        {
            s_clock.min = 0u;
            s_clock.hour++;
            if (s_clock.hour >= 24u)
            {
                s_clock.hour = 0u;         /* 基础版：日期不前移，等校时 */
            }
        }
    }
    s_dirty_time = 1u;
}

void App_SegScan(void)
{
    Seg_ScanStep();
}

/* ==========================================================================
 * 初始化与主循环
 * ========================================================================*/
static void App_KeyInit(void)
{
    GPIO_InitTypeDef gpio = {0};

    __HAL_RCC_GPIOE_CLK_ENABLE();

    gpio.Pin  = KEY_H_PIN | KEY_M_PIN | KEY_S_PIN;
    gpio.Mode = GPIO_MODE_INPUT;
    gpio.Pull = GPIO_PULLUP;          /* 按键按下接地，读到 0 */
    HAL_GPIO_Init(KEY_PORT, &gpio);
}

void App_Init(void)
{
    s_q_head = 0u;
    s_q_tail = 0u;

    s_clock.year  = 26u;
    s_clock.month = 1u;
    s_clock.day   = 1u;
    s_clock.hour  = 0u;
    s_clock.min   = 0u;
    s_clock.sec   = 0u;
    s_weekday     = Proto_WeekdayOf(&s_clock);

    s_seq            = 0u;
    s_next_sample_ms = HAL_GetTick() + SAMPLE_PERIOD_MS;   /* 上电先等 2.1s */

    App_KeyInit();
    App_DrawStaticFrame();

    Seg_Init();
    Seg_SetTime(0u, 0u, 0u);

    s_dirty_time = 1u;
    s_dirty_date = 1u;
    s_dirty_env  = 1u;
    s_dirty_link = 1u;
}

void App_Loop(void)
{
    App_HandleUart();
    App_HandleKeys();
    App_TrySample();
    App_RefreshUi();

    /* 数码管时间跟时钟同步，只在变化时才写 */
    if ((s_lcd_h != s_clock.hour) || (s_lcd_m != s_clock.min) || (s_lcd_s != s_clock.sec))
    {
        s_lcd_h = s_clock.hour;
        s_lcd_m = s_clock.min;
        s_lcd_s = s_clock.sec;
        Seg_SetTime(s_lcd_h, s_lcd_m, s_lcd_s);
    }
}
