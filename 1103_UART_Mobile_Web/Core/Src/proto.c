/**
  ******************************************************************************
  * @file    proto.c
  * @brief   协议实现：一边收字节一边判断，宁可丢也不要错位
  *
  * 三条规则（也是实验报告要讲清楚的）：
  *   1) 下行 7 字节没有帧头。0xFF 在任何字段位置都非法（2255 年、255 月），
  *      所以上位机发帧前先连发 7 个 0xFF，设备把这些字节全丢掉，边界必回 0。
  *      0x00 不行：它在"年"位置是合法的 2000 年，会被当帧首吞进去。
  *   2) 任何一个字段越界，立刻把"当前这个字节"当新的帧首重试，
  *      这样即使没有 0xFF 探测，1~6 字节的错位也能自己收敛回正确边界。
  *   3) 上行是整行 ASCII，不能再插旧版的"收到 1 字节回 1 个二进制计数"，
  *      否则整行被污染，PC 按逗号切分时就解析不出来。
  ******************************************************************************
  */
#include <stdio.h>
#include <string.h>

#include "proto.h"
#include "main.h"

#define TX_SIZE 96u

static uint8_t s_frame[PROTO_DLEN];
static uint8_t s_pos;

static uint8_t s_text_on;
static char    s_text[PROTO_TEXT_MAX];
static uint8_t s_text_len;

static uint32_t s_resync;
static uint32_t s_good;
static uint32_t s_bad;

static char s_tx[TX_SIZE];

/* ------------------------------------------------------------------------- */
uint8_t Proto_DaysInMonth(uint8_t year2, uint8_t month)
{
    static const uint8_t k_dim[12] =
    {
        31u, 28u, 31u, 30u, 31u, 30u, 31u, 31u, 30u, 31u, 30u, 31u
    };
    uint16_t y;
    uint8_t  leap;

    if ((month < 1u) || (month > 12u))
    {
        return 0u;
    }

    y    = (uint16_t)(2000u + year2);
    leap = (uint8_t)((((y % 4u) == 0u) && ((y % 100u) != 0u)) || ((y % 400u) == 0u));

    if ((month == 2u) && (leap != 0u))
    {
        return 29u;
    }
    return k_dim[month - 1u];
}

static uint8_t Proto_Weekday(uint8_t year2, uint8_t month, uint8_t day)
{
    static const uint8_t k_t[12] = {0u, 3u, 2u, 5u, 0u, 3u, 5u, 1u, 4u, 6u, 2u, 4u};
    uint16_t y;
    uint8_t  w;

    y = (uint16_t)(2000u + year2);
    if (month < 3u)
    {
        y = (uint16_t)(y - 1u);
    }
    w = (uint8_t)((y + (y / 4u) - (y / 100u) + (y / 400u)
                   + k_t[month - 1u] + day) % 7u);

    return (uint8_t)((w == 0u) ? 7u : w);       /* 1=周一 … 7=周日 */
}

uint8_t Proto_WeekdayOf(const proto_cal_t *c)
{
    return Proto_Weekday(c->year, c->month, c->day);
}

/* ------------------------------------------------------------------------- */
static void Proto_Write(void)
{
    (void)HAL_UART_Transmit(&huart1, (uint8_t *)s_tx,
                            (uint16_t)strlen(s_tx), 100u);
}

static void Proto_CalToBuf(const proto_cal_t *c, char date[11], char time[9])
{
    (void)sprintf(date, "%04u-%02u-%02u",
                  (unsigned)(2000u + c->year), (unsigned)c->month, (unsigned)c->day);
    (void)sprintf(time, "%02u:%02u:%02u",
                  (unsigned)c->hour, (unsigned)c->min, (unsigned)c->sec);
}

/* ------------------------------------------------------------------------- */
void Proto_Init(void)
{
    memset(s_frame, 0, sizeof(s_frame));
    memset(s_text, 0, sizeof(s_text));
    s_pos      = 0u;
    s_text_on  = 0u;
    s_text_len = 0u;
    s_resync   = 0u;
    s_good     = 0u;
    s_bad      = 0u;
}

proto_ev_t Proto_Feed(uint8_t byte, proto_cal_t *out,
                      char *text, uint8_t text_size)
{
    uint8_t dim;
    uint8_t sum;

    /* ---------------- 文本命令：'@' … '\n' ---------------- */
    if (s_text_on != 0u)
    {
        if (byte == (uint8_t)'\n')
        {
            s_text_on = 0u;
            s_text[s_text_len] = '\0';
            if ((text != 0) && (text_size > 0u))
            {
                (void)strncpy(text, s_text, (size_t)(text_size - 1u));
                text[text_size - 1u] = '\0';
            }
            return PROTO_EV_TEXT;
        }
        if ((byte != (uint8_t)'\r') && (s_text_len < (PROTO_TEXT_MAX - 1u)))
        {
            s_text[s_text_len] = (char)byte;
            s_text_len++;
        }
        return PROTO_EV_NONE;
    }

    for (;;)
    {
        switch (s_pos)
        {
        case 0u:                                   /* 帧首：年 */
            if (byte == (uint8_t)'@')
            {
                s_text_on  = 1u;
                s_text_len = 0u;
                s_text[s_text_len] = '@';
                s_text_len = 1u;
                return PROTO_EV_NONE;
            }
            if (byte == 0xFFu)                     /* 探测字节：丢，清边界 */
            {
                s_resync++;
                return PROTO_EV_NONE;
            }
            if (byte > 99u)                        /* 乱码：等下一个字节 */
            {
                return PROTO_EV_NONE;
            }
            s_frame[0] = byte;
            s_pos = 1u;
            return PROTO_EV_NONE;

        case 1u:                                   /* 月 */
            if ((byte < 1u) || (byte > 12u))
            {
                s_pos = 0u;                        /* 当前字节重新当帧首 */
                continue;
            }
            s_frame[1] = byte;
            s_pos = 2u;
            return PROTO_EV_NONE;

        case 2u:                                   /* 日 */
            dim = Proto_DaysInMonth(s_frame[0], s_frame[1]);
            if ((byte < 1u) || (byte > dim))
            {
                s_pos = 0u;
                continue;
            }
            s_frame[2] = byte;
            s_pos = 3u;
            return PROTO_EV_NONE;

        case 3u:                                   /* 时 */
            if (byte > 23u)
            {
                s_pos = 0u;
                continue;
            }
            s_frame[3] = byte;
            s_pos = 4u;
            return PROTO_EV_NONE;

        case 4u:                                   /* 分 */
            if (byte > 59u)
            {
                s_pos = 0u;
                continue;
            }
            s_frame[4] = byte;
            s_pos = 5u;
            return PROTO_EV_NONE;

        case 5u:                                   /* 秒 */
            if (byte > 59u)
            {
                s_pos = 0u;
                continue;
            }
            s_frame[5] = byte;
            s_pos = 6u;
            return PROTO_EV_NONE;

        default:                                   /* 校验和 */
            s_frame[6] = byte;
            s_pos = 0u;

            sum = (uint8_t)(s_frame[0] + s_frame[1] + s_frame[2]
                            + s_frame[3] + s_frame[4] + s_frame[5]);
            if (sum != byte)
            {
                s_bad++;
                return PROTO_EV_TIME_REJ_SUM;
            }

            out->year  = s_frame[0];
            out->month = s_frame[1];
            out->day   = s_frame[2];
            out->hour  = s_frame[3];
            out->min   = s_frame[4];
            out->sec   = s_frame[5];
            s_good++;
            return PROTO_EV_TIME_OK;
        }
    }
}

/* ------------------------------------------------------------------------- */
void Proto_SendEnv(uint32_t seq, int16_t t10, uint16_t h10, const proto_cal_t *c)
{
    char d[11];
    char t[9];

    Proto_CalToBuf(c, d, t);
    (void)sprintf(s_tx, "ENV,%lu,%d,%u,OK,%s,%s\r\n",
                  (unsigned long)seq, (int)t10, (unsigned)h10, d, t);
    Proto_Write();
}

void Proto_SendErr(const char *code, uint32_t fails, const proto_cal_t *c)
{
    char d[11];
    char t[9];

    Proto_CalToBuf(c, d, t);
    (void)sprintf(s_tx, "ERR,%s,%lu,%s,%s\r\n",
                  code, (unsigned long)fails, d, t);
    Proto_Write();
}

void Proto_SendTimeOk(const proto_cal_t *c)
{
    char d[11];
    char t[9];

    Proto_CalToBuf(c, d, t);
    (void)sprintf(s_tx, "TIME,OK,%s %s\r\n", d, t);
    Proto_Write();
}

void Proto_SendTimeRej(const char *why)
{
    (void)sprintf(s_tx, "TIME,REJ,%s\r\n", why);
    Proto_Write();
}

void Proto_SendAck(const char *what, const char *arg)
{
    if (arg != 0)
    {
        (void)sprintf(s_tx, "ACK,%s,%s\r\n", what, arg);
    }
    else
    {
        (void)sprintf(s_tx, "ACK,%s\r\n", what);
    }
    Proto_Write();
}

uint32_t Proto_ResyncCount(void) { return s_resync; }
uint32_t Proto_GoodFrames(void)  { return s_good;   }
uint32_t Proto_BadFrames(void)   { return s_bad;    }
