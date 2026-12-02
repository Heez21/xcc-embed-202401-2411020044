/**
  ******************************************************************************
  * @file    bsp_lcd.c
  * @brief   ILI9341 驱动 + 5x7 点阵字符渲染
  *
  * 总线：FSMC NE4，16 位，A6 作 RS（0x6C00007E = 命令，0x6C000080 = 数据）
  * 方向：横屏 320x240（MADCTL = 0x68，即 MX | MV | BGR）
  *
  * 画字思路：把 5x7 字模按 scale 放大成方块，逐行做"连续点合并"再填矩形，
  * 这样一屏文字只需要几十次填充调用，不用每像素一次。
  ******************************************************************************
  */
#include <string.h>

#include "bsp_lcd.h"
#include "main.h"
#include "font5x7.h"

#define LCD_CMD  (*(volatile uint16_t *)LCD_REG_ADDR)
#define LCD_DAT  (*(volatile uint16_t *)LCD_RAM_ADDR)

/* ------------------------------------------------------------------------- */
/* 底层：命令 / 数据 / 开窗                                                  */
/* ------------------------------------------------------------------------- */
static void Lcd_WriteCmd(uint16_t cmd)
{
    LCD_CMD = cmd;
}

static void Lcd_WriteData(uint16_t dat)
{
    LCD_DAT = dat;
}

static void Lcd_Window(uint16_t x, uint16_t y, uint16_t w, uint16_t h)
{
    uint16_t x1 = (uint16_t)(x + w - 1u);
    uint16_t y1 = (uint16_t)(y + h - 1u);

    Lcd_WriteCmd(0x2Au);                 /* 列地址 */
    Lcd_WriteData(x >> 8);  Lcd_WriteData(x & 0xFFu);
    Lcd_WriteData(x1 >> 8); Lcd_WriteData(x1 & 0xFFu);

    Lcd_WriteCmd(0x2Bu);                 /* 行地址 */
    Lcd_WriteData(y >> 8);  Lcd_WriteData(y & 0xFFu);
    Lcd_WriteData(y1 >> 8); Lcd_WriteData(y1 & 0xFFu);

    Lcd_WriteCmd(0x2Cu);                 /* 开始写显存 */
}

/* ------------------------------------------------------------------------- */
/* 面板初始化（ILI9341 标准上电序列，参数取自该屏 datasheet 推荐值）          */
/* ------------------------------------------------------------------------- */
static void Lcd_PanelInit(void)
{
    static const uint8_t b_cf[]  = {0x00, 0xC1, 0x30};
    static const uint8_t b_ed[]  = {0x64, 0x03, 0x12, 0x81};
    static const uint8_t b_e8[]  = {0x85, 0x10, 0x7A};
    static const uint8_t b_cb[]  = {0x39, 0x2C, 0x00, 0x34, 0x02};
    static const uint8_t b_ea[]  = {0x00, 0x00};
    static const uint8_t b_c0[]  = {0x1B};
    static const uint8_t b_c1[]  = {0x01};
    static const uint8_t b_c5[]  = {0x30, 0x30};
    static const uint8_t b_c7[]  = {0xB7};
    static const uint8_t b_36[]  = {0x68};                 /* 横屏 + BGR */
    static const uint8_t b_3a[]  = {0x55};                 /* 16 位/像素 */
    static const uint8_t b_b1[]  = {0x00, 0x1A};
    static const uint8_t b_b6[]  = {0x0A, 0xA2};
    static const uint8_t b_f2[]  = {0x00};
    static const uint8_t b_26[]  = {0x01};
    static const uint8_t b_e0[]  = {0x0F, 0x2A, 0x28, 0x08, 0x0E, 0x08, 0x54,
                                    0xA9, 0x43, 0x0A, 0x0F, 0x00, 0x00, 0x00, 0x00};
    static const uint8_t b_e1[]  = {0x00, 0x15, 0x17, 0x07, 0x11, 0x06, 0x2B,
                                    0x56, 0x3C, 0x05, 0x10, 0x0F, 0x3F, 0x3F, 0x0F};

    struct { uint8_t cmd; uint8_t len; const uint8_t *dat; } seq[] =
    {
        {0xCFu, sizeof(b_cf), b_cf},
        {0xEDu, sizeof(b_ed), b_ed},
        {0xE8u, sizeof(b_e8), b_e8},
        {0xCBu, sizeof(b_cb), b_cb},
        {0xEAu, sizeof(b_ea), b_ea},
        {0xC0u, sizeof(b_c0), b_c0},
        {0xC1u, sizeof(b_c1), b_c1},
        {0xC5u, sizeof(b_c5), b_c5},
        {0xC7u, sizeof(b_c7), b_c7},
        {0x36u, sizeof(b_36), b_36},
        {0x3Au, sizeof(b_3a), b_3a},
        {0xB1u, sizeof(b_b1), b_b1},
        {0xB6u, sizeof(b_b6), b_b6},
        {0xF2u, sizeof(b_f2), b_f2},
        {0x26u, sizeof(b_26), b_26},
        {0xE0u, sizeof(b_e0), b_e0},
        {0xE1u, sizeof(b_e1), b_e1},
    };

    uint32_t i;
    uint32_t k;

    for (i = 0u; i < (sizeof(seq) / sizeof(seq[0])); i++)
    {
        Lcd_WriteCmd(seq[i].cmd);
        for (k = 0u; k < (uint32_t)seq[i].len; k++)
        {
            Lcd_WriteData(seq[i].dat[k]);
        }
    }

    /* F7 只有一个参数 0x20（Pump ratio），单独发，避免和表里的定长循环混淆 */
    Lcd_WriteCmd(0xF7u);
    Lcd_WriteData(0x20u);

    /* 全屏开窗，避免残留窗口导致花屏 */
    Lcd_Window(0u, 0u, LCD_W, LCD_H);

    Lcd_WriteCmd(0x11u);                   /* 退出睡眠 */
    HAL_Delay(120u);

    Lcd_WriteCmd(0x29u);                   /* 开显示 */
    HAL_Delay(20u);
}

/* ------------------------------------------------------------------------- */
/* 对外接口                                                                  */
/* ------------------------------------------------------------------------- */
void Lcd_Init(void)
{
    /* Bus_Init() 已经把 FSMC 与引脚配好，这里只做面板初始化 */
    HAL_Delay(50u);
    Lcd_PanelInit();
    Lcd_Clear(LCD_BLACK);
}

void Lcd_Fill(uint16_t x, uint16_t y, uint16_t w, uint16_t h, uint16_t color)
{
    uint32_t n;

    if ((w == 0u) || (h == 0u))
    {
        return;
    }
    if ((x >= LCD_W) || (y >= LCD_H))
    {
        return;
    }
    if ((uint32_t)x + w > LCD_W)
    {
        w = (uint16_t)(LCD_W - x);
    }
    if ((uint32_t)y + h > LCD_H)
    {
        h = (uint16_t)(LCD_H - y);
    }

    Lcd_Window(x, y, w, h);

    n = (uint32_t)w * (uint32_t)h;
    while (n-- != 0u)
    {
        LCD_DAT = color;
    }
}

void Lcd_Clear(uint16_t color)
{
    Lcd_Fill(0u, 0u, LCD_W, LCD_H, color);
}

uint16_t Lcd_TextW(const char *s, uint8_t scale)
{
    if ((s == 0) || (scale == 0u))
    {
        return 0u;
    }
    return (uint16_t)(strlen(s) * (LCD_GLYPH_W + 1u) * scale - scale);
}

void Lcd_Text(uint16_t x, uint16_t y, const char *s, uint8_t scale,
              uint16_t fg, uint16_t bg)
{
    uint16_t cx = x;
    uint16_t cw;
    const uint8_t *glyph;
    uint8_t  row;
    uint8_t  col;
    uint8_t  run;
    uint8_t  run_start;

    if ((s == 0) || (scale == 0u))
    {
        return;
    }

    cw = (uint16_t)((LCD_GLYPH_W + 1u) * scale);      /* 含 1 列字间距 */

    while (*s != '\0')
    {
        char ch = *s;

        /* 先用背景色铺满整个字格，等于做了"擦除 + 绘制" */
        if (bg != fg)
        {
            Lcd_Fill(cx, y, cw, (uint16_t)((LCD_GLYPH_H + 1u) * scale), bg);
        }

        if ((ch < (char)FONT5X7_FIRST) || (ch > (char)FONT5X7_LAST))
        {
            ch = ' ';
        }
        glyph = k_font5x7[(uint8_t)ch - FONT5X7_FIRST];

        for (row = 0u; row < LCD_GLYPH_H; row++)
        {
            col = 0u;
            while (col < LCD_GLYPH_W)
            {
                /* 跳过空白，把连续的点合成一个矩形 */
                if (((glyph[col] >> row) & 1u) == 0u)
                {
                    col++;
                    continue;
                }
                run_start = col;
                run = 0u;
                while ((col < LCD_GLYPH_W) && (((glyph[col] >> row) & 1u) != 0u))
                {
                    run++;
                    col++;
                }
                Lcd_Fill((uint16_t)(cx + run_start * scale),
                         (uint16_t)(y + row * scale),
                         (uint16_t)(run * scale),
                         scale, fg);
            }
        }

        cx = (uint16_t)(cx + cw);
        s++;
    }
}
