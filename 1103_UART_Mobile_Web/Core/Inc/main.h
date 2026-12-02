/**
  ******************************************************************************
  * @file    main.h
  * @brief   全局公共头：HAL 入口、板级地址与引脚定义
  *
  * 板卡：星火 STM32F407ZET6（HSE 8MHz，SYSCLK 168MHz）
  * 本文件只放"硬件事实"，不放业务逻辑。
  ******************************************************************************
  */
#ifndef __MAIN_H
#define __MAIN_H

#ifdef __cplusplus
extern "C" {
#endif

#include "stm32f4xx_hal.h"

/* ---------------- 外设句柄（定义在各自模块，避免重复定义） -------------- */
extern TIM_HandleTypeDef  htim6;      /* 1 Hz  软件时钟 */
extern TIM_HandleTypeDef  htim7;      /* 1 kHz 数码管扫描 */
extern UART_HandleTypeDef huart1;     /* 115200 8N1，上报 + 校时 */

/* ---------------- FSMC 片选分配 ---------------- */
/* NE3 -> 数码管：只需要写数据，地址固定 */
#define SEG_BASE        0x68000000u
/* NE4 -> LCD：A6 当 RS，故偏移 0x7E（A6 对应地址位 7，内部右移一位） */
#define LCD_REG_ADDR    (0x6C000000u | 0x0000007Eu)
#define LCD_RAM_ADDR    (0x6C000000u | 0x0000007Eu + 2u)

/* ---------------- 引脚 ---------------- */
#define DHT_PORT        GPIOC
#define DHT_PIN         GPIO_PIN_13    /* 板载 DHT11 数据线 */

#define KEY_PORT        GPIOE
#define KEY_H_PIN       GPIO_PIN_0     /* 调"时" */
#define KEY_M_PIN       GPIO_PIN_1     /* 调"分" */
#define KEY_S_PIN       GPIO_PIN_2     /* 调"秒" */

/* ---------------- 全局错误处理 ---------------- */
void Error_Handler(void);

#ifdef __cplusplus
}
#endif

#endif /* __MAIN_H */
