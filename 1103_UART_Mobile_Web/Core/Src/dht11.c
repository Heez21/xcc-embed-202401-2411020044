/**
  ******************************************************************************
  * @file    dht11.c
  * @brief   DHT11 单总线时序（自己按 datasheet 写，不用任何现成驱动）
  *
  * 时序要点：
  *   1. 主机拉低 ≥18ms，再释放（上拉）20~40us；
  *   2. 传感器回 80us 低 + 80us 高作为应答；
  *   3. 之后 40 位数据：每位先 50us 低，随后高电平持续 26~28us 表示 0、
  *      70us 表示 1。所以"量高电平宽度"就能区分 0/1。
  *
  * 计时用 DWT 周期计数器（168MHz，1us = 168 个周期），比 HAL_Delay 精确。
  * 40 位读取约 4ms，全程关中断，避免 TIM7/USART 中断把脉宽量歪；
  * 4ms 只会让数码管少扫 4 帧，肉眼看不出来。
  ******************************************************************************
  */
#include "dht11.h"
#include "main.h"

#define DHT_CYCLES_PER_US   (SystemCoreClock / 1000000u)

/* 超时阈值（微秒），按 datasheet 留了余量 */
#define DHT_T_WAIT_LOW      120u
#define DHT_T_WAIT_HIGH     120u
#define DHT_T_BIT_1_MIN      60u      /* 高电平 > 60us 判为 1 */

Dht_Data g_dht;

/* ------------------------------------------------------------------------- */
static void Dht_DwtInit(void)
{
    CoreDebug->DEMCR |= CoreDebug_DEMCR_TRCENA_Msk;
    DWT->CYCCNT = 0u;
    DWT->CTRL  |= DWT_CTRL_CYCCNTENA_Msk;
}

static void Dht_DelayUs(uint32_t us)
{
    uint32_t start = DWT->CYCCNT;
    uint32_t ticks = us * DHT_CYCLES_PER_US;

    while ((DWT->CYCCNT - start) < ticks)
    {
    }
}

/* 引脚方向切换：0 = 主机输出（开漏），1 = 主机输入（上拉） */
static void Dht_PinOut(void)
{
    GPIO_InitTypeDef gpio = {0};

    gpio.Pin   = DHT_PIN;
    gpio.Mode  = GPIO_MODE_OUTPUT_OD;
    gpio.Pull  = GPIO_PULLUP;
    gpio.Speed = GPIO_SPEED_FREQ_HIGH;
    HAL_GPIO_Init(DHT_PORT, &gpio);
}

static void Dht_PinIn(void)
{
    GPIO_InitTypeDef gpio = {0};

    gpio.Pin  = DHT_PIN;
    gpio.Mode = GPIO_MODE_INPUT;
    gpio.Pull = GPIO_PULLUP;
    HAL_GPIO_Init(DHT_PORT, &gpio);
}

/* 等引脚变成 level，超过 timeout_us 认为失败 */
static uint8_t Dht_WaitLevel(GPIO_PinState level, uint32_t timeout_us)
{
    uint32_t start = DWT->CYCCNT;
    uint32_t ticks = timeout_us * DHT_CYCLES_PER_US;

    while (HAL_GPIO_ReadPin(DHT_PORT, DHT_PIN) != level)
    {
        if ((DWT->CYCCNT - start) > ticks)
        {
            return 0u;
        }
    }
    return 1u;
}

/* ------------------------------------------------------------------------- */
void Dht_Init(void)
{
    GPIO_InitTypeDef gpio = {0};

    __HAL_RCC_GPIOC_CLK_ENABLE();

    gpio.Pin   = DHT_PIN;
    gpio.Mode  = GPIO_MODE_OUTPUT_OD;
    gpio.Pull  = GPIO_PULLUP;
    gpio.Speed = GPIO_SPEED_FREQ_HIGH;
    HAL_GPIO_Init(DHT_PORT, &gpio);
    HAL_GPIO_WritePin(DHT_PORT, DHT_PIN, GPIO_PIN_SET);   /* 空闲为高 */

    Dht_DwtInit();

    g_dht.valid    = 0u;
    g_dht.last_err = DHT_ERR_NONE;
    g_dht.ok_count = 0u;
    g_dht.err_count = 0u;
}

uint8_t Dht_Read(void)
{
    uint8_t  buf[5] = {0, 0, 0, 0, 0};
    uint8_t  i;
    uint8_t  bit;
    uint8_t  sum;
    uint32_t primask;
    uint32_t t0;

    /* ---------- 起始信号 ---------- */
    Dht_PinOut();
    HAL_GPIO_WritePin(DHT_PORT, DHT_PIN, GPIO_PIN_RESET);
    HAL_Delay(18u);                       /* datasheet 要求 ≥18ms */
    HAL_GPIO_WritePin(DHT_PORT, DHT_PIN, GPIO_PIN_SET);
    Dht_DelayUs(30u);
    Dht_PinIn();

    /* ---------- 应答：80us 低 + 80us 高 ---------- */
    if (Dht_WaitLevel(GPIO_PIN_RESET, DHT_T_WAIT_LOW) == 0u)
    {
        g_dht.last_err = DHT_ERR_TIMEOUT;
        g_dht.err_count++;
        return 0u;
    }
    if (Dht_WaitLevel(GPIO_PIN_SET, DHT_T_WAIT_HIGH) == 0u)
    {
        g_dht.last_err = DHT_ERR_TIMEOUT;
        g_dht.err_count++;
        return 0u;
    }

    /* ---------- 40 位数据（关中断，保证脉宽测量准确） ---------- */
    primask = __get_PRIMASK();
    __disable_irq();

    for (i = 0u; i < 40u; i++)
    {
        /* 每位以 50us 低电平开始 */
        if (Dht_WaitLevel(GPIO_PIN_RESET, DHT_T_WAIT_LOW) == 0u)
        {
            __set_PRIMASK(primask);
            g_dht.last_err = DHT_ERR_TIMEOUT;
            g_dht.err_count++;
            return 0u;
        }
        if (Dht_WaitLevel(GPIO_PIN_SET, DHT_T_WAIT_HIGH) == 0u)
        {
            __set_PRIMASK(primask);
            g_dht.last_err = DHT_ERR_TIMEOUT;
            g_dht.err_count++;
            return 0u;
        }

        /* 高电平持续时间决定 0 还是 1 */
        t0 = DWT->CYCCNT;
        if (Dht_WaitLevel(GPIO_PIN_RESET, DHT_T_WAIT_LOW) == 0u)
        {
            /* 高电平一直不结束：脉宽异常 */
            __set_PRIMASK(primask);
            g_dht.last_err = DHT_ERR_WIDTH;
            g_dht.err_count++;
            return 0u;
        }
        bit = (((DWT->CYCCNT - t0) / DHT_CYCLES_PER_US) > DHT_T_BIT_1_MIN) ? 1u : 0u;

        buf[i / 8u] = (uint8_t)((buf[i / 8u] << 1) | bit);
    }

    __set_PRIMASK(primask);

    /* ---------- 校验：前 4 字节之和的低 8 位 ---------- */
    sum = (uint8_t)(buf[0] + buf[1] + buf[2] + buf[3]);
    if (sum != buf[4])
    {
        g_dht.last_err = DHT_ERR_SUM;
        g_dht.err_count++;
        return 0u;
    }

    g_dht.humi_i    = buf[0];
    g_dht.humi_d    = buf[1];
    g_dht.temp_i    = buf[2];
    g_dht.temp_d    = (uint8_t)(buf[3] & 0x7Fu);
    g_dht.negative  = (uint8_t)((buf[3] & 0x80u) ? 1u : 0u);
    g_dht.valid     = 1u;
    g_dht.last_err  = DHT_ERR_NONE;
    g_dht.ok_count++;
    return 1u;
}

int16_t Dht_Temp10(void)
{
    int16_t v = (int16_t)((int16_t)g_dht.temp_i * 10 + (int16_t)g_dht.temp_d);

    return (g_dht.negative != 0u) ? (int16_t)(-v) : v;
}

uint16_t Dht_Humi10(void)
{
    return (uint16_t)((uint16_t)g_dht.humi_i * 10u + (uint16_t)g_dht.humi_d);
}
