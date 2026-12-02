#ifndef __TIM_H
#define __TIM_H

#include "main.h"

extern TIM_HandleTypeDef htim3;    /* 选做：PWM 输入捕获 */
extern TIM_HandleTypeDef htim6;    /* 1 ms 应用节拍 */
extern TIM_HandleTypeDef htim10;   /* PF6 PWM 输出 */

void MX_TIM3_Init(void);
void MX_TIM6_Init(void);
void MX_TIM10_Init(void);

#endif /* __TIM_H */
