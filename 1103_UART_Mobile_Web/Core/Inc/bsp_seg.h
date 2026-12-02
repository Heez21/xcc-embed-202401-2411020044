/**
  ******************************************************************************
  * @file    bsp_seg.h
  * @brief   6 位数码管（FSMC NE3，高字节位选 / 低字节段码）
  ******************************************************************************
  */
#ifndef __BSP_SEG_H
#define __BSP_SEG_H

#ifdef __cplusplus
extern "C" {
#endif

#include <stdint.h>

void Seg_Init(void);
void Seg_SetTime(uint8_t hour, uint8_t min, uint8_t sec);
void Seg_ScanStep(void);        /* 放在 1kHz 定时器中断里调用 */

#ifdef __cplusplus
}
#endif

#endif /* __BSP_SEG_H */
