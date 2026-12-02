/**
  ******************************************************************************
  * @file    stm32f4xx_it.c
  * @brief   中断入口：每个中断只留一份，业务逻辑全部转给 app.c
  ******************************************************************************
  */
#include "main.h"
#include "app.h"

/* ---------------- Cortex-M4 内核异常 ---------------- */
void NMI_Handler(void)
{
    while (1)
    {
    }
}

void HardFault_Handler(void)
{
    while (1)
    {
    }
}

void MemManage_Handler(void)
{
    while (1)
    {
    }
}

void BusFault_Handler(void)
{
    while (1)
    {
    }
}

void UsageFault_Handler(void)
{
    while (1)
    {
    }
}

void SVC_Handler(void)
{
}

void DebugMon_Handler(void)
{
}

void PendSV_Handler(void)
{
}

void SysTick_Handler(void)
{
    HAL_IncTick();
}

/* ---------------- 外设中断 ---------------- */
void TIM6_DAC_IRQHandler(void)
{
    HAL_TIM_IRQHandler(&htim6);
}

void TIM7_IRQHandler(void)
{
    HAL_TIM_IRQHandler(&htim7);
}

void USART1_IRQHandler(void)
{
    HAL_UART_IRQHandler(&huart1);
}
