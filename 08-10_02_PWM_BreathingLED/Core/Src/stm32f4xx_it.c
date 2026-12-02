/**
  ******************************************************************************
  * @file    stm32f4xx_it.c
  * @brief   中断服务例程：只做 HAL 层派发，业务全部交给 app.c 的回调与主循环
  ******************************************************************************
  */
#include "main.h"
#include "stm32f4xx_it.h"
#include "tim.h"

void NMI_Handler(void)             { }
void HardFault_Handler(void)       { while (1) { } }
void MemManage_Handler(void)       { while (1) { } }
void BusFault_Handler(void)        { while (1) { } }
void UsageFault_Handler(void)      { while (1) { } }
void SVC_Handler(void)             { }
void DebugMon_Handler(void)        { }
void PendSV_Handler(void)          { }

/* HAL 默认时基：SysTick 1 ms，只服务 HAL_Delay / HAL_GetTick，
   应用节拍由 TIM6 独立提供，两者不混用 */
void SysTick_Handler(void)
{
  HAL_IncTick();
}

/* 注意：HAL_GPIO_EXTI_IRQHandler() 只有引脚号、没有端口参数。
   EXTI0 线上本工程只把 PE0 映射到该线（SYSCFG EXTICR），所以能唯一确定端口。 */
void EXTI0_IRQHandler(void)
{
  HAL_GPIO_EXTI_IRQHandler(GPIO_PIN_0);
}

void EXTI1_IRQHandler(void)
{
  HAL_GPIO_EXTI_IRQHandler(GPIO_PIN_1);
}

void EXTI2_IRQHandler(void)
{
  HAL_GPIO_EXTI_IRQHandler(GPIO_PIN_2);
}

/* TIM6 全局中断与 DAC 共用向量 TIM6_DAC_IRQn */
void TIM6_DAC_IRQHandler(void)
{
  HAL_TIM_IRQHandler(&htim6);
}

/* 选做：TIM3 输入捕获中断（ENABLE_PWM_CAPTURE=0 时 NVIC 未使能，不会进入） */
void TIM3_IRQHandler(void)
{
  HAL_TIM_IRQHandler(&htim3);
}
