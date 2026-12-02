/**
  ******************************************************************************
  * @file    app.h
  * @brief   业务层入口：软件时钟、按键、界面、上报、串口命令
  ******************************************************************************
  */
#ifndef __APP_H
#define __APP_H

#ifdef __cplusplus
extern "C" {
#endif

#include <stdint.h>

void App_Init(void);
void App_Loop(void);

/* 中断入口调用 */
void App_ClockTick(void);            /* TIM6 · 1Hz */
void App_SegScan(void);              /* TIM7 · 1kHz */
void App_RxByte(uint8_t byte);       /* USART1 接收中断 */

#ifdef __cplusplus
}
#endif

#endif /* __APP_H */
