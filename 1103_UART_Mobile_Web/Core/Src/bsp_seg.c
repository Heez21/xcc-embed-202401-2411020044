/**
  ******************************************************************************
  * @file    bsp_seg.c
  * @brief   数码管动态扫描：TIM7 每 1ms 点亮一位，6 位轮流
  *
  * 硬件约定（共阳数码管 + 位选低有效）：
  *   写 16 位到 0x68000000，高字节 = 位选（0xFE 起逐位左移），
  *   低字节 = 段码（0xC0 是数字 0）。
  * 第 2、4 位（从 0 数）把段码最高位清掉，正好让小数点亮，显示成 HH.MM.SS。
  ******************************************************************************
  */
#include "bsp_seg.h"
#include "main.h"

#define SEG_REG  (*(volatile uint16_t *)SEG_BASE)

static const uint8_t k_seg_code[10] =
{
    0xC0u, 0xF9u, 0xA4u, 0xB0u, 0x99u, 0x92u, 0x82u, 0xF8u, 0x80u, 0x90u
};

static const uint8_t k_seg_sel[6] =
{
    0xFEu, 0xFDu, 0xFBu, 0xF7u, 0xEFu, 0xDFu
};

static uint8_t s_digit[6];       /* 待显示的 6 个数字 */
static uint8_t s_pos;            /* 当前扫描到第几位 */

void Seg_Init(void)
{
    uint8_t i;

    for (i = 0u; i < 6u; i++)
    {
        s_digit[i] = 0u;
    }
    s_pos = 0u;
    SEG_REG = 0xFFFFu;           /* 全灭，避免上电乱码 */
}

void Seg_SetTime(uint8_t hour, uint8_t min, uint8_t sec)
{
    s_digit[0] = (uint8_t)(hour / 10u);
    s_digit[1] = (uint8_t)(hour % 10u);
    s_digit[2] = (uint8_t)(min  / 10u);
    s_digit[3] = (uint8_t)(min  % 10u);
    s_digit[4] = (uint8_t)(sec  / 10u);
    s_digit[5] = (uint8_t)(sec  % 10u);
}

void Seg_ScanStep(void)
{
    uint8_t seg = k_seg_code[s_digit[s_pos] % 10u];

    if ((s_pos == 1u) || (s_pos == 3u))
    {
        seg = (uint8_t)(seg & 0x7Fu);      /* 点亮该位的小数点 */
    }

    SEG_REG = (uint16_t)(((uint16_t)k_seg_sel[s_pos] << 8) | (uint16_t)seg);

    s_pos++;
    if (s_pos >= 6u)
    {
        s_pos = 0u;
    }
}
