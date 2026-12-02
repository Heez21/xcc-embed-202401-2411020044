/**
  ******************************************************************************
  * @file    main.c
  * @brief   DHT11 采集 + LCD/数码管显示 + USART1 上报（CubeMX + Keil 路线）
  *
  * 实验：串口上报与手机网页监测
  *   本地：LCD 显示日期时间与温湿度，数码管走秒，按键调时
  *   上行：USART1 115200 8N1，文本 ENV/ERR/ACK/TIME
  *   下行：7 字节校时帧（无帧头，靠 0xFF 清边界）
  *
  * 时钟：HSE 8MHz -> PLL -> SYSCLK 168MHz，APB1 42MHz（定时器 84MHz）
  ******************************************************************************
  */
#include "main.h"
#include "bsp_bus.h"
#include "bsp_lcd.h"
#include "bsp_seg.h"
#include "dht11.h"
#include "proto.h"
#include "app.h"

TIM_HandleTypeDef  htim6;
TIM_HandleTypeDef  htim7;
UART_HandleTypeDef huart1;

static uint8_t s_rx_byte;

/* ------------------------------------------------------------------------- */
static void SystemClock_Config(void)
{
    RCC_OscInitTypeDef osc = {0};
    RCC_ClkInitTypeDef clk = {0};

    __HAL_RCC_PWR_CLK_ENABLE();
    __HAL_PWR_VOLTAGESCALING_CONFIG(PWR_REGULATOR_VOLTAGE_SCALE1);

    osc.OscillatorType = RCC_OSCILLATORTYPE_HSE;
    osc.HSEState       = RCC_HSE_ON;
    osc.PLL.PLLState   = RCC_PLL_ON;
    osc.PLL.PLLSource  = RCC_PLLSOURCE_HSE;
    osc.PLL.PLLM       = 8u;        /* 8MHz / 8 = 1MHz */
    osc.PLL.PLLN       = 336u;      /* 1MHz * 336 = 336MHz */
    osc.PLL.PLLP       = RCC_PLLP_DIV2;   /* 168MHz */
    osc.PLL.PLLQ       = 7u;
    if (HAL_RCC_OscConfig(&osc) != HAL_OK)
    {
        Error_Handler();
    }

    clk.ClockType      = RCC_CLOCKTYPE_HCLK | RCC_CLOCKTYPE_SYSCLK
                       | RCC_CLOCKTYPE_PCLK1 | RCC_CLOCKTYPE_PCLK2;
    clk.SYSCLKSource   = RCC_SYSCLKSOURCE_PLLCLK;
    clk.AHBCLKDivider  = RCC_SYSCLK_DIV1;      /* HCLK 168MHz */
    clk.APB1CLKDivider = RCC_HCLK_DIV4;        /* APB1 42MHz，定时器 84MHz */
    clk.APB2CLKDivider = RCC_HCLK_DIV2;        /* APB2 84MHz */
    if (HAL_RCC_ClockConfig(&clk, FLASH_LATENCY_5) != HAL_OK)
    {
        Error_Handler();
    }
}

/* ------------------------------------------------------------------------- */
static void Tim6_Init(void)
{
    TIM_ClockConfigTypeDef  clk = {0};
    TIM_MasterConfigTypeDef mst = {0};

    __HAL_RCC_TIM6_CLK_ENABLE();

    htim6.Instance               = TIM6;
    htim6.Init.Prescaler         = 8399u;      /* 84MHz/(8399+1) = 10kHz */
    htim6.Init.CounterMode       = TIM_COUNTERMODE_UP;
    htim6.Init.Period            = 9999u;      /* 10kHz/10000 = 1Hz */
    htim6.Init.AutoReloadPreload = TIM_AUTORELOAD_PRELOAD_DISABLE;
    if (HAL_TIM_Base_Init(&htim6) != HAL_OK)
    {
        Error_Handler();
    }

    clk.ClockSource = TIM_CLOCKSOURCE_INTERNAL;
    if (HAL_TIM_ConfigClockSource(&htim6, &clk) != HAL_OK)
    {
        Error_Handler();
    }

    mst.MasterOutputTrigger = TIM_TRGO_RESET;
    mst.MasterSlaveMode     = TIM_MASTERSLAVEMODE_DISABLE;
    if (HAL_TIMEx_MasterConfigSynchronization(&htim6, &mst) != HAL_OK)
    {
        Error_Handler();
    }

    HAL_NVIC_SetPriority(TIM6_DAC_IRQn, 3u, 0u);
    HAL_NVIC_EnableIRQ(TIM6_DAC_IRQn);
}

static void Tim7_Init(void)
{
    TIM_ClockConfigTypeDef  clk = {0};
    TIM_MasterConfigTypeDef mst = {0};

    __HAL_RCC_TIM7_CLK_ENABLE();

    htim7.Instance               = TIM7;
    htim7.Init.Prescaler         = 83u;        /* 84MHz/(83+1) = 1MHz */
    htim7.Init.CounterMode       = TIM_COUNTERMODE_UP;
    htim7.Init.Period            = 999u;       /* 1MHz/1000 = 1kHz */
    htim7.Init.AutoReloadPreload = TIM_AUTORELOAD_PRELOAD_DISABLE;
    if (HAL_TIM_Base_Init(&htim7) != HAL_OK)
    {
        Error_Handler();
    }

    clk.ClockSource = TIM_CLOCKSOURCE_INTERNAL;
    if (HAL_TIM_ConfigClockSource(&htim7, &clk) != HAL_OK)
    {
        Error_Handler();
    }

    mst.MasterOutputTrigger = TIM_TRGO_RESET;
    mst.MasterSlaveMode     = TIM_MASTERSLAVEMODE_DISABLE;
    if (HAL_TIMEx_MasterConfigSynchronization(&htim7, &mst) != HAL_OK)
    {
        Error_Handler();
    }

    HAL_NVIC_SetPriority(TIM7_IRQn, 1u, 0u);   /* 数码管扫描最优先，避免闪 */
    HAL_NVIC_EnableIRQ(TIM7_IRQn);
}

static void Uart1_Init(void)
{
    GPIO_InitTypeDef gpio = {0};

    __HAL_RCC_USART1_CLK_ENABLE();
    __HAL_RCC_GPIOA_CLK_ENABLE();

    gpio.Pin       = GPIO_PIN_9 | GPIO_PIN_10;   /* PA9 TX / PA10 RX */
    gpio.Mode      = GPIO_MODE_AF_PP;
    gpio.Pull      = GPIO_PULLUP;
    gpio.Speed     = GPIO_SPEED_FREQ_VERY_HIGH;
    gpio.Alternate = GPIO_AF7_USART1;
    HAL_GPIO_Init(GPIOA, &gpio);

    huart1.Instance          = USART1;
    huart1.Init.BaudRate     = 115200u;
    huart1.Init.WordLength   = UART_WORDLENGTH_8B;
    huart1.Init.StopBits     = UART_STOPBITS_1;
    huart1.Init.Parity       = UART_PARITY_NONE;
    huart1.Init.Mode         = UART_MODE_TX_RX;
    huart1.Init.HwFlowCtl    = UART_HWCONTROL_NONE;
    huart1.Init.OverSampling = UART_OVERSAMPLING_16;
    if (HAL_UART_Init(&huart1) != HAL_OK)
    {
        Error_Handler();
    }

    HAL_NVIC_SetPriority(USART1_IRQn, 2u, 0u);
    HAL_NVIC_EnableIRQ(USART1_IRQn);
}

/* ------------------------------------------------------------------------- */
/* 定时器节拍：TIM6 走秒，TIM7 扫数码管                                        */
/* ------------------------------------------------------------------------- */
void HAL_TIM_PeriodElapsedCallback(TIM_HandleTypeDef *htim)
{
    if (htim->Instance == TIM6)
    {
        App_ClockTick();
    }
    else if (htim->Instance == TIM7)
    {
        App_SegScan();
    }
    else
    {
        /* 其它定时器不使用 */
    }
}

/* 串口：收 1 字节 -> 入队 -> 立刻续订下一字节 */
void HAL_UART_RxCpltCallback(UART_HandleTypeDef *huart)
{
    if (huart->Instance == USART1)
    {
        App_RxByte(s_rx_byte);
        (void)HAL_UART_Receive_IT(&huart1, &s_rx_byte, 1u);
    }
}

void HAL_UART_ErrorCallback(UART_HandleTypeDef *huart)
{
    if (huart->Instance == USART1)
    {
        __HAL_UART_CLEAR_OREFLAG(huart);
        (void)HAL_UART_Receive_IT(&huart1, &s_rx_byte, 1u);
    }
}

void Error_Handler(void)
{
    __disable_irq();
    while (1)
    {
    }
}

/* ------------------------------------------------------------------------- */
int main(void)
{
    HAL_Init();

    SystemClock_Config();

    Bus_Init();          /* FSMC：NE4 给 LCD，NE3 给数码管 */
    Lcd_Init();          /* ILI9341 上电序列 */
    Dht_Init();          /* PC13 + DWT */
    Proto_Init();        /* 协议状态机清零 */
    App_Init();          /* 首屏 + 数码管 + 采样计划 */

    Tim6_Init();
    Tim7_Init();
    Uart1_Init();

    (void)HAL_UART_Receive_IT(&huart1, &s_rx_byte, 1u);

    (void)HAL_TIM_Base_Start_IT(&htim6);
    (void)HAL_TIM_Base_Start_IT(&htim7);

    while (1)
    {
        App_Loop();
    }
}

#ifdef USE_FULL_ASSERT
void assert_failed(uint8_t *file, uint32_t line)
{
    (void)file;
    (void)line;
}
#endif
