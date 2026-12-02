#ifndef __MAIN_H
#define __MAIN_H

#ifdef __cplusplus
extern "C" {
#endif

#include "stm32f4xx_hal.h"

/* ---------------------------------------------------------------------------
 * 星火开发板（STM32F407ZET6）硬件连接
 *   K1 / K2 / K3 : 按键矩阵底行的三列，分别接 PE0 / PE1 / PE2，上拉、按下低电平
 *   PE4~PE6      : 按键矩阵行线，软件输出低电平，兼容"矩阵/独立"跳线帽任意挡位
 *   L1~L8        : PF0~PF7，低电平点亮；本实验只使用 L7 = PF6
 *   PF6          : AF3 -> TIM10_CH1，PWM 输出（不再作为普通 GPIO 翻转）
 *   PA6          : AF2 -> TIM3_CH1，选做输入捕获（需与 PF6 飞线连接并共地）
 * ------------------------------------------------------------------------- */

#define K1_Pin              GPIO_PIN_0
#define K1_GPIO_Port        GPIOE
#define K2_Pin              GPIO_PIN_1
#define K2_GPIO_Port        GPIOE
#define K3_Pin              GPIO_PIN_2
#define K3_GPIO_Port        GPIOE
#define KEY_ROW_PINS        (GPIO_PIN_4 | GPIO_PIN_5 | GPIO_PIN_6)

#define LED7_Pin            GPIO_PIN_6
#define LED7_GPIO_Port      GPIOF
/* 除 L7 外的 7 个 LED 置高电平（熄灭），避免浮空微亮 */
#define LED_OTHER_PINS      (GPIO_PIN_0 | GPIO_PIN_1 | GPIO_PIN_2 | GPIO_PIN_3 | \
                             GPIO_PIN_4 | GPIO_PIN_5 | GPIO_PIN_7)

#define CAP_Pin             GPIO_PIN_6
#define CAP_GPIO_Port       GPIOA

void Error_Handler(void);

#ifdef __cplusplus
}
#endif

#endif /* __MAIN_H */
