/**
  ******************************************************************************
  * @file    dht11.h
  * @brief   DHT11 单总线驱动（PC13）
  ******************************************************************************
  */
#ifndef __DHT11_H
#define __DHT11_H

#ifdef __cplusplus
extern "C" {
#endif

#include <stdint.h>

/* 失败原因，与上行报文 ERR,<code> 一一对应 */
#define DHT_ERR_NONE     0u
#define DHT_ERR_TIMEOUT  1u      /* 传感器没响应 */
#define DHT_ERR_WIDTH    2u      /* 脉宽不在 26~28us / 70us 窗口 */
#define DHT_ERR_SUM      3u      /* 校验和不匹配 */

typedef struct
{
    uint8_t  humi_i;        /* 湿度整数 */
    uint8_t  humi_d;        /* 湿度小数（DHT11 恒为 0） */
    uint8_t  temp_i;        /* 温度整数 */
    uint8_t  temp_d;        /* 温度小数 */
    uint8_t  negative;      /* 1 = 零下 */
    uint8_t  valid;         /* 至少成功读过一次 */
    uint8_t  last_err;      /* 最近一次失败原因，成功时清 0 */
    uint32_t ok_count;
    uint32_t err_count;
} Dht_Data;

extern Dht_Data g_dht;

void    Dht_Init(void);
uint8_t Dht_Read(void);          /* 1 = 成功；0 = 失败（g_dht.last_err 说明原因） */
int16_t Dht_Temp10(void);        /* 温度 ×10，失败时保持上次值 */
uint16_t Dht_Humi10(void);       /* 湿度 ×10 */

#ifdef __cplusplus
}
#endif

#endif /* __DHT11_H */
