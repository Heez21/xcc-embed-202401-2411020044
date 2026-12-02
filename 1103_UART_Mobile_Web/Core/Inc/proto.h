/**
  ******************************************************************************
  * @file    proto.h
  * @brief   业务协议：文本上行（ENV/ERR/ACK/TIME）+ 7 字节二进制下行
  ******************************************************************************
  */
#ifndef __PROTO_H
#define __PROTO_H

#ifdef __cplusplus
extern "C" {
#endif

#include <stdint.h>

#define PROTO_VER        "V1.1"
#define PROTO_DLEN       7u          /* 下行帧长：YY MM DD hh mm ss SUM */
#define PROTO_TEXT_MAX   24u

typedef struct
{
    uint8_t year;      /* 20xx 的后两位 */
    uint8_t month;
    uint8_t day;
    uint8_t hour;
    uint8_t min;
    uint8_t sec;
} proto_cal_t;

typedef enum
{
    PROTO_EV_NONE = 0,
    PROTO_EV_TIME_OK,          /* 收到合法完整帧，时钟可以写 */
    PROTO_EV_TIME_REJ_RANGE,   /* 字段越界（如 2 月 30 日） */
    PROTO_EV_TIME_REJ_SUM,     /* 校验和不匹配 */
    PROTO_EV_TEXT              /* 收到 @ 开头的文本命令 */
} proto_ev_t;

void       Proto_Init(void);
proto_ev_t Proto_Feed(uint8_t byte, proto_cal_t *out,
                      char *text, uint8_t text_size);

void Proto_SendEnv(uint32_t seq, int16_t t10, uint16_t h10, const proto_cal_t *c);
void Proto_SendErr(const char *code, uint32_t fails, const proto_cal_t *c);
void Proto_SendTimeOk(const proto_cal_t *c);
void Proto_SendTimeRej(const char *why);
void Proto_SendAck(const char *what, const char *arg);

uint8_t    Proto_DaysInMonth(uint8_t year2, uint8_t month);
uint8_t    Proto_WeekdayOf(const proto_cal_t *c);
uint32_t Proto_ResyncCount(void);
uint32_t Proto_GoodFrames(void);
uint32_t Proto_BadFrames(void);

#ifdef __cplusplus
}
#endif

#endif /* __PROTO_H */
