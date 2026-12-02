/**
  ******************************************************************************
  * @file    bsp_bus.c
  * @brief   FSMC 总线初始化：16 位数据宽度，NE4 走 LCD，NE3 走数码管
  *
  * 时序说明（HCLK = 168MHz，1 个 HCLK ≈ 5.95ns）：
  *   NE4（LCD）：写周期需要给足建立/保持时间，AddressSetup 15、DataSetup 60，
  *               慢一点没关系，ILI9341 的写周期上限很宽松；
  *   NE3（数码管）：只有"写一个 16 位数"这一个动作，用最短时序即可。
  *
  * 引脚全部是 AF12（FSMC）。注意 PE0/PE1 是按键，绝不能在这里占掉。
  ******************************************************************************
  */
#include "bsp_bus.h"
#include "main.h"

static SRAM_HandleTypeDef s_lcd;      /* NE4 · LCD */
static SRAM_HandleTypeDef s_seg;      /* NE3 · 数码管 */

static void Bus_GpioInit(void)
{
    GPIO_InitTypeDef gpio = {0};

    __HAL_RCC_GPIOD_CLK_ENABLE();
    __HAL_RCC_GPIOE_CLK_ENABLE();
    __HAL_RCC_GPIOF_CLK_ENABLE();
    __HAL_RCC_GPIOG_CLK_ENABLE();

    gpio.Mode      = GPIO_MODE_AF_PP;
    gpio.Pull      = GPIO_NOPULL;
    gpio.Speed     = GPIO_SPEED_FREQ_VERY_HIGH;
    gpio.Alternate = GPIO_AF12_FSMC;

    /* A6 —— LCD 的 RS（命令/数据区分） */
    gpio.Pin = GPIO_PIN_12;
    HAL_GPIO_Init(GPIOF, &gpio);

    /* D4..D12 */
    gpio.Pin = GPIO_PIN_7 | GPIO_PIN_8 | GPIO_PIN_9 | GPIO_PIN_10
             | GPIO_PIN_11 | GPIO_PIN_12 | GPIO_PIN_13 | GPIO_PIN_14
             | GPIO_PIN_15;
    HAL_GPIO_Init(GPIOE, &gpio);

    /* D0..D3、D13..D15、NOE、NWE */
    gpio.Pin = GPIO_PIN_0 | GPIO_PIN_1 | GPIO_PIN_4 | GPIO_PIN_5
             | GPIO_PIN_8 | GPIO_PIN_9 | GPIO_PIN_10
             | GPIO_PIN_14 | GPIO_PIN_15;
    HAL_GPIO_Init(GPIOD, &gpio);

    /* NE3、NE4 */
    gpio.Pin = GPIO_PIN_10 | GPIO_PIN_12;
    HAL_GPIO_Init(GPIOG, &gpio);
}

static void Bus_BankInit(SRAM_HandleTypeDef *hs, uint32_t bank,
                         uint32_t addr_setup, uint32_t addr_hold, uint32_t data_setup)
{
    FSMC_NORSRAM_TimingTypeDef t = {0};

    hs->Instance  = FSMC_NORSRAM_DEVICE;
    hs->Extended  = FSMC_NORSRAM_EXTENDED_DEVICE;

    hs->Init.NSBank             = bank;
    hs->Init.DataAddressMux     = FSMC_DATA_ADDRESS_MUX_DISABLE;
    hs->Init.MemoryType         = FSMC_MEMORY_TYPE_SRAM;
    hs->Init.MemoryDataWidth    = FSMC_NORSRAM_MEM_BUS_WIDTH_16;
    hs->Init.BurstAccessMode    = FSMC_BURST_ACCESS_MODE_DISABLE;
    hs->Init.WaitSignalPolarity = FSMC_WAIT_SIGNAL_POLARITY_LOW;
    hs->Init.WrapMode           = FSMC_WRAP_MODE_DISABLE;
    hs->Init.WaitSignalActive   = FSMC_WAIT_TIMING_BEFORE_WS;
    hs->Init.WriteOperation     = FSMC_WRITE_OPERATION_ENABLE;
    hs->Init.WaitSignal         = FSMC_WAIT_SIGNAL_DISABLE;
    hs->Init.ExtendedMode       = FSMC_EXTENDED_MODE_DISABLE;   /* 读写用同一套时序 */
    hs->Init.AsynchronousWait   = FSMC_ASYNCHRONOUS_WAIT_DISABLE;
    hs->Init.WriteBurst         = FSMC_WRITE_BURST_DISABLE;
    hs->Init.PageSize           = FSMC_PAGE_SIZE_NONE;

    t.AddressSetupTime      = addr_setup;
    t.AddressHoldTime       = addr_hold;
    t.DataSetupTime         = data_setup;
    t.BusTurnAroundDuration = 0;
    t.CLKDivision           = 16;
    t.DataLatency           = 17;
    t.AccessMode            = FSMC_ACCESS_MODE_A;

    if (HAL_SRAM_Init(hs, &t, &t) != HAL_OK)
    {
        Error_Handler();
    }
}

void Bus_Init(void)
{
    __HAL_RCC_FSMC_CLK_ENABLE();

    Bus_GpioInit();

    Bus_BankInit(&s_lcd, FSMC_NORSRAM_BANK4, 15u, 15u, 60u);
    Bus_BankInit(&s_seg, FSMC_NORSRAM_BANK3,  0u,  0u, 15u);
}
