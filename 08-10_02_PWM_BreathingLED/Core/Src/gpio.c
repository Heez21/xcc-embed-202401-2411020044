/**
  ******************************************************************************
  * @file    gpio.c
  * @brief   K1/K2/K3 下降沿外部中断（PE0/PE1/PE2，上拉）+ 其余 LED 熄灭 + 按键行线兼容
  ******************************************************************************
  */
#include "gpio.h"

void MX_GPIO_Init(void)
{
  GPIO_InitTypeDef g = {0};

  __HAL_RCC_GPIOE_CLK_ENABLE();
  __HAL_RCC_GPIOF_CLK_ENABLE();
  __HAL_RCC_GPIOH_CLK_ENABLE();

  /* L1~L6、L8 输出高电平熄灭；L7(PF6) 交给 TIM10_CH1 的 AF3，不在此配置 */
  HAL_GPIO_WritePin(GPIOF, LED_OTHER_PINS, GPIO_PIN_SET);
  g.Pin   = LED_OTHER_PINS;
  g.Mode  = GPIO_MODE_OUTPUT_PP;
  g.Pull  = GPIO_NOPULL;
  g.Speed = GPIO_SPEED_FREQ_LOW;
  HAL_GPIO_Init(GPIOF, &g);

  /* K1(PE0) / K2(PE1) / K3(PE2)：下降沿外部中断，内部上拉，按下为低电平 */
  g.Pin  = K1_Pin;
  g.Mode = GPIO_MODE_IT_FALLING;
  g.Pull = GPIO_PULLUP;
  HAL_GPIO_Init(K1_GPIO_Port, &g);

  g.Pin = K2_Pin;
  HAL_GPIO_Init(K2_GPIO_Port, &g);

  g.Pin = K3_Pin;
  HAL_GPIO_Init(K3_GPIO_Port, &g);

  HAL_NVIC_SetPriority(EXTI0_IRQn, 2, 0);
  HAL_NVIC_EnableIRQ(EXTI0_IRQn);
  HAL_NVIC_SetPriority(EXTI1_IRQn, 2, 0);
  HAL_NVIC_EnableIRQ(EXTI1_IRQn);
  HAL_NVIC_SetPriority(EXTI2_IRQn, 2, 0);
  HAL_NVIC_EnableIRQ(EXTI2_IRQn);
}

/**
  * @brief  按键矩阵行线 PE4/PE5/PE6 输出低电平
  * @note   课程要求 P8 的 2、3 脚短接使 K1 所在行接地。本函数再做一层软件兼容：
  *         无论"矩阵/独立"跳线帽在哪个挡位，底行按键按下时列线 PE0/PE1/PE2
  *         都能被可靠拉低，从而触发 EXTI 下降沿。
  *         注意 P8 的 1 脚与 2、3 脚不要同时接通，接线前按课程资料核对。
  */
void Key_Row_Low_Init(void)
{
  GPIO_InitTypeDef g = {0};

  HAL_GPIO_WritePin(GPIOE, KEY_ROW_PINS, GPIO_PIN_RESET);
  g.Pin   = KEY_ROW_PINS;
  g.Mode  = GPIO_MODE_OUTPUT_PP;
  g.Pull  = GPIO_NOPULL;
  g.Speed = GPIO_SPEED_FREQ_LOW;
  HAL_GPIO_Init(GPIOE, &g);
}
