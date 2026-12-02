/**
  ******************************************************************************
  * @file    bsp_bus.h
  * @brief   FSMC 外部总线初始化（LCD 用 NE4，数码管用 NE3）
  ******************************************************************************
  */
#ifndef __BSP_BUS_H
#define __BSP_BUS_H

#ifdef __cplusplus
extern "C" {
#endif

#include <stdint.h>

/* 一次性配好 FSMC 时钟、全部数据/地址/控制引脚，并把两个片选都初始化。
   必须在 Lcd_Init() 和 Seg_Init() 之前调用。 */
void Bus_Init(void);

#ifdef __cplusplus
}
#endif

#endif /* __BSP_BUS_H */
