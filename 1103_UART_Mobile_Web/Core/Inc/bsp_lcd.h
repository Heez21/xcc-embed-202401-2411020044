/**
  ******************************************************************************
  * @file    bsp_lcd.h
  * @brief   ILI9341（320x240）+ 自带 5x7 字模的最小显示库
  *
  * 只提供本实验要用的四件事：清屏、填矩形、量文字宽度、画字符串。
  * 不依赖任何第三方 GUI，全部代码可见、可讲。
  ******************************************************************************
  */
#ifndef __BSP_LCD_H
#define __BSP_LCD_H

#ifdef __cplusplus
extern "C" {
#endif

#include <stdint.h>

#define LCD_W       320u
#define LCD_H       240u

/* RGB565 */
#define LCD_BLACK   0x0000u
#define LCD_WHITE   0xFFFFu
#define LCD_RED     0xF800u
#define LCD_GREEN   0x07E0u
#define LCD_BLUE    0x001Fu
#define LCD_CYAN    0x07FFu
#define LCD_YELLOW  0xFFE0u
#define LCD_GRAY    0x8410u
#define LCD_DARK    0x10A2u    /* 深蓝灰底 */
#define LCD_ORANGE  0xFD20u

/* 字符单元：5x7 像素，右侧留 1 列、下方留 1 行做字间距 */
#define LCD_GLYPH_W 5u
#define LCD_GLYPH_H 7u

void     Lcd_Init(void);
void     Lcd_Clear(uint16_t color);
void     Lcd_Fill(uint16_t x, uint16_t y, uint16_t w, uint16_t h, uint16_t color);
uint16_t Lcd_TextW(const char *s, uint8_t scale);
void     Lcd_Text(uint16_t x, uint16_t y, const char *s, uint8_t scale,
                  uint16_t fg, uint16_t bg);

#ifdef __cplusplus
}
#endif

#endif /* __BSP_LCD_H */
