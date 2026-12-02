/**
  ******************************************************************************
  * @file    tim.c
  * @brief   TIM6 1 ms 节拍 / TIM10_CH1 10 kHz PWM / TIM3_CH1 输入捕获（选做）
  *          写法与课程教材第 09、10 章例程一致（STM32CubeMX 生成风格）
  ******************************************************************************
  */
#include "tim.h"
#include "app.h"

/* CubeMX 自定义的 MspPostInit 不是 HAL 标准接口，头文件里没有声明，
   需要先给原型，否则 C99 下隐式声明会与后面的定义冲突 */
void HAL_TIM_MspPostInit(TIM_HandleTypeDef *h);

TIM_HandleTypeDef htim3;
TIM_HandleTypeDef htim6;
TIM_HandleTypeDef htim10;

/* TIM6：APB1 定时器时钟 84 MHz
 * (PSC+1)(ARR+1)/84 MHz = 84 x 1000 / 84 MHz = 1 ms */
void MX_TIM6_Init(void)
{
  TIM_MasterConfigTypeDef sMasterConfig = {0};

  htim6.Instance = TIM6;
  htim6.Init.Prescaler = 84 - 1;
  htim6.Init.CounterMode = TIM_COUNTERMODE_UP;
  htim6.Init.Period = 1000 - 1;
  htim6.Init.AutoReloadPreload = TIM_AUTORELOAD_PRELOAD_DISABLE;
  if (HAL_TIM_Base_Init(&htim6) != HAL_OK) { Error_Handler(); }

  sMasterConfig.MasterOutputTrigger = TIM_TRGO_RESET;
  sMasterConfig.MasterSlaveMode = TIM_MASTERSLAVEMODE_DISABLE;
  if (HAL_TIMEx_MasterConfigSynchronization(&htim6, &sMasterConfig) != HAL_OK)
  {
    Error_Handler();
  }
}

/* TIM10_CH1 -> PF6(AF3)：APB2 定时器时钟 168 MHz
 * 168 MHz / [(20+1)(799+1)] = 168 MHz / 16800 = 10 kHz */
void MX_TIM10_Init(void)
{
  TIM_OC_InitTypeDef sConfigOC = {0};

  htim10.Instance = TIM10;
  htim10.Init.Prescaler = 21 - 1;            /* PSC = 20 */
  htim10.Init.CounterMode = TIM_COUNTERMODE_UP;
  htim10.Init.Period = 800 - 1;              /* ARR = 799 */
  htim10.Init.ClockDivision = TIM_CLOCKDIVISION_DIV1;
  htim10.Init.AutoReloadPreload = TIM_AUTORELOAD_PRELOAD_DISABLE;
  if (HAL_TIM_Base_Init(&htim10) != HAL_OK) { Error_Handler(); }
  if (HAL_TIM_PWM_Init(&htim10) != HAL_OK)  { Error_Handler(); }

  sConfigOC.OCMode     = TIM_OCMODE_PWM1;
  sConfigOC.Pulse      = CCR_MAX;            /* 上电常亮：有效占空比 100% */
  sConfigOC.OCPolarity = TIM_OCPOLARITY_LOW; /* 输出低电平有效，LED 低有效 */
  sConfigOC.OCFastMode = TIM_OCFAST_DISABLE;
  if (HAL_TIM_PWM_ConfigChannel(&htim10, &sConfigOC, TIM_CHANNEL_1) != HAL_OK)
  {
    Error_Handler();
  }
  __HAL_TIM_ENABLE_OCxPRELOAD(&htim10, TIM_CHANNEL_1);  /* 启用 CCR1 预装载 */
  HAL_TIM_MspPostInit(&htim10);                        /* PF6 -> AF3_TIM10 */
}

/* 选做：TIM3_CH1(PA6, AF2) PWM 输入模式
 * 84 MHz / (83+1) = 1 MHz 计数时钟 -> 1 us/计数，10 kHz PWM 周期约 100 计数 */
void MX_TIM3_Init(void)
{
  TIM_SlaveConfigTypeDef  sSlaveConfig  = {0};
  TIM_IC_InitTypeDef      sConfigIC     = {0};
  TIM_MasterConfigTypeDef sMasterConfig = {0};

  htim3.Instance = TIM3;
  htim3.Init.Prescaler = 84 - 1;
  htim3.Init.CounterMode = TIM_COUNTERMODE_UP;
  htim3.Init.Period = 65535;                 /* 16 位最大值，兼作超时保护 */
  htim3.Init.ClockDivision = TIM_CLOCKDIVISION_DIV1;
  htim3.Init.AutoReloadPreload = TIM_AUTORELOAD_PRELOAD_DISABLE;
  if (HAL_TIM_IC_Init(&htim3) != HAL_OK) { Error_Handler(); }

  sSlaveConfig.SlaveMode        = TIM_SLAVEMODE_RESET;
  sSlaveConfig.InputTrigger     = TIM_TS_TI1FP1;
  sSlaveConfig.TriggerPolarity  = TIM_INPUTCHANNELPOLARITY_RISING;
  sSlaveConfig.TriggerPrescaler = TIM_ICPSC_DIV1;
  sSlaveConfig.TriggerFilter    = 0;
  if (HAL_TIM_SlaveConfigSynchro(&htim3, &sSlaveConfig) != HAL_OK)
  {
    Error_Handler();
  }

  /* CH1 直接输入、上升沿：捕获周期 */
  sConfigIC.ICPolarity  = TIM_INPUTCHANNELPOLARITY_RISING;
  sConfigIC.ICSelection = TIM_ICSELECTION_DIRECTTI;
  sConfigIC.ICPrescaler = TIM_ICPSC_DIV1;
  sConfigIC.ICFilter    = 0;
  if (HAL_TIM_IC_ConfigChannel(&htim3, &sConfigIC, TIM_CHANNEL_1) != HAL_OK)
  {
    Error_Handler();
  }
  /* CH2 间接输入、下降沿：捕获高电平宽度（同一物理引脚 TI1，无需第二根线） */
  sConfigIC.ICPolarity  = TIM_INPUTCHANNELPOLARITY_FALLING;
  sConfigIC.ICSelection = TIM_ICSELECTION_INDIRECTTI;
  if (HAL_TIM_IC_ConfigChannel(&htim3, &sConfigIC, TIM_CHANNEL_2) != HAL_OK)
  {
    Error_Handler();
  }

  sMasterConfig.MasterOutputTrigger = TIM_TRGO_RESET;
  sMasterConfig.MasterSlaveMode = TIM_MASTERSLAVEMODE_DISABLE;
  if (HAL_TIMEx_MasterConfigSynchronization(&htim3, &sMasterConfig) != HAL_OK)
  {
    Error_Handler();
  }
}

/* ------------------------------- MSP ----------------------------------- */
void HAL_TIM_Base_MspInit(TIM_HandleTypeDef *h)
{
  if (h->Instance == TIM6)
  {
    __HAL_RCC_TIM6_CLK_ENABLE();
    HAL_NVIC_SetPriority(TIM6_DAC_IRQn, 1, 0);
    HAL_NVIC_EnableIRQ(TIM6_DAC_IRQn);
  }
  else if (h->Instance == TIM10)
  {
    __HAL_RCC_TIM10_CLK_ENABLE();
  }
}

/* 部分 HAL 版本 PWM_Init 会调用本函数，重复开时钟无副作用 */
void HAL_TIM_PWM_MspInit(TIM_HandleTypeDef *h)
{
  if (h->Instance == TIM10)
  {
    __HAL_RCC_TIM10_CLK_ENABLE();
  }
}

void HAL_TIM_IC_MspInit(TIM_HandleTypeDef *h)
{
  GPIO_InitTypeDef g = {0};

  if (h->Instance == TIM3)
  {
    __HAL_RCC_TIM3_CLK_ENABLE();
    __HAL_RCC_GPIOA_CLK_ENABLE();
    /**TIM3 GPIO Configuration: PA6 -> TIM3_CH1 (AF2) */
    g.Pin       = CAP_Pin;
    g.Mode      = GPIO_MODE_AF_PP;
    g.Pull      = GPIO_NOPULL;
    g.Speed     = GPIO_SPEED_FREQ_LOW;
    g.Alternate = GPIO_AF2_TIM3;
    HAL_GPIO_Init(CAP_GPIO_Port, &g);

    HAL_NVIC_SetPriority(TIM3_IRQn, 3, 0);
    HAL_NVIC_EnableIRQ(TIM3_IRQn);
  }
}

/* PF6 复用为 TIM10_CH1（CubeMX 的 MspPostInit 写法） */
void HAL_TIM_MspPostInit(TIM_HandleTypeDef *h)
{
  GPIO_InitTypeDef g = {0};

  if (h->Instance == TIM10)
  {
    __HAL_RCC_GPIOF_CLK_ENABLE();
    /**TIM10 GPIO Configuration: PF6 -> TIM10_CH1 (AF3) */
    g.Pin       = LED7_Pin;
    g.Mode      = GPIO_MODE_AF_PP;
    g.Pull      = GPIO_NOPULL;
    g.Speed     = GPIO_SPEED_FREQ_LOW;
    g.Alternate = GPIO_AF3_TIM10;
    HAL_GPIO_Init(LED7_GPIO_Port, &g);
  }
}
