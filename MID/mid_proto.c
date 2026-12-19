/*
 * mid_proto.c —— 组帧与解析
 * ============================================================================
 * 这是纯函数集合：不碰串口、不碰 Flash、不建任务，所以可以在 PC 上用 gcc 直接
 * 编进来做单元测试（HOST/pc_monitor/proto.py 有一份等价的 Python 实现，
 * 两边用同一组测试向量验证，保证 CRC 与字段顺序完全一致）。
 * ============================================================================
 */
#define LOG_TAG "PROTO"

#include <string.h>

#include "mid_proto.h"
#include "bsp_flash.h"
#include "fmt.h"
#include "log.h"

static uint16_t s_devid = 1u;

/* ------------------------------------------------------------ 工具 */
static uint16_t finish(char *buf, uint16_t cap, uint16_t pos)
{
    uint16_t crc;

    if (pos == 0u || (uint16_t)(pos + 6u) >= cap) {
        return 0u;
    }
    crc = proto_crc16(buf, pos);
    (void)fmt_snprintf(buf + pos, (size_t)(cap - pos), "*%04X\r\n", crc);
    return (uint16_t)(strlen(buf) + 1u);
}

uint16_t proto_crc16(const char *s, uint16_t n)
{
    return bsp_crc16(s, n);
}

static uint16_t put_head(char *buf, uint16_t cap, uint32_t ts, uint16_t seq,
                         const char *type)
{
    size_t len = fmt_snprintf(buf, cap, "%s%u,%02u,%u,%lu,%s",
                              PROTO_HEAD, PROTO_VER, s_devid, seq,
                              (unsigned long)ts, type);
    if (len >= cap) {
        return 0u;
    }
    return (uint16_t)len;
}

/* ------------------------------------------------------------ 心跳 */
uint16_t proto_pack_hb(char *buf, uint16_t cap, uint16_t seq)
{
    uint16_t pos;
    extern uint32_t mid_time_now(void);

    pos = put_head(buf, cap, mid_time_now(), seq, "HB");
    if (pos == 0u) {
        return 0u;
    }
    pos += (uint16_t)fmt_snprintf(buf + pos, cap - pos, ",%u", 0);
    return finish(buf, cap, pos);
}

/* ------------------------------------------------------------ 频谱快照 */
/* 载荷：<点数>,<rssi0>,<rssi1>,...  每个场强 1 个十进制数，用逗号分隔。
 * 206 个点大约 600 字节 —— 超过一帧上限时自动抽稀成每 2 点取 1 个。 */
uint16_t proto_pack_spec(char *buf, uint16_t cap, const spectrum_t *s,
                         uint16_t seq)
{
    uint16_t pos;
    uint16_t i;
    uint8_t  step = 1u;
    extern uint32_t mid_time_now(void);

    if (buf == NULL || s == NULL) {
        return 0u;
    }

    /* 一帧最多 PROTO_MAX_LEN，206 个点放不下就抽稀 */
    if (FM_POINTS > 160u) {
        step = 2u;
    }

    pos = put_head(buf, cap, s->ts ? s->ts : mid_time_now(), seq, "SPEC");
    if (pos == 0u) {
        return 0u;
    }
    pos += (uint16_t)fmt_snprintf(buf + pos, cap - pos, ",%u,%u",
                                  (unsigned)(FM_POINTS / step),
                                  (unsigned)s->noise_floor);
    for (i = 0; i < FM_POINTS; i += step) {
        if ((uint16_t)(pos + 4u) >= cap) {
            return 0u;
        }
        pos += (uint16_t)fmt_snprintf(buf + pos, cap - pos, ",%u",
                                      (unsigned)s->rssi[i]);
    }
    return finish(buf, cap, pos);
}

/* ------------------------------------------------------------ 告警 */
uint16_t proto_pack_alarm(char *buf, uint16_t cap, const alarm_t *a,
                          uint16_t seq)
{
    uint16_t pos;

    if (buf == NULL || a == NULL) {
        return 0u;
    }
    pos = put_head(buf, cap, a->ts, seq, "EVT");
    if (pos == 0u) {
        return 0u;
    }
    pos += (uint16_t)fmt_snprintf(buf + pos, cap - pos,
                                  ",%u,%u,%u,%02X,%u,%u",
                                  (unsigned)a->freq, (unsigned)a->rssi,
                                  (unsigned)a->score, (unsigned)a->reason,
                                  (unsigned)a->state, (unsigned)a->seq);
    return finish(buf, cap, pos);
}

/* ------------------------------------------------------------ 确认 */
uint16_t proto_pack_ack(char *buf, uint16_t cap, uint16_t seq,
                        const char *what, int ok)
{
    uint16_t pos;
    extern uint32_t mid_time_now(void);

    pos = put_head(buf, cap, mid_time_now(), seq, "ACK");
    if (pos == 0u) {
        return 0u;
    }
    pos += (uint16_t)fmt_snprintf(buf + pos, cap - pos, ",%s,%d",
                                  what ? what : "-", ok ? 1 : 0);
    return finish(buf, cap, pos);
}

/* ------------------------------------------------------------ 文本回显 */
uint16_t proto_pack_text(char *buf, uint16_t cap, const char *text,
                         uint16_t seq)
{
    uint16_t pos;
    extern uint32_t mid_time_now(void);

    if (buf == NULL || text == NULL) {
        return 0u;
    }
    pos = put_head(buf, cap, mid_time_now(), seq, "TXT");
    if (pos == 0u) {
        return 0u;
    }
    pos += (uint16_t)fmt_snprintf(buf + pos, cap - pos, ",%s", text);
    return finish(buf, cap, pos);
}

/* ------------------------------------------------------------ 解析 */
/* 支持上位机下发的命令帧：
 *   $CMD,SCAN*XXXX
 *   $CMD,THR,5*XXXX
 *   $CMD,WLADD,981,5,15*XXXX
 *   $CMD,WLDEL,981*XXXX
 *   $CMD,PERIOD,300*XXXX
 *   （NET 不支持网络下发：参数是字符串，走串口命令）
 *   $CMD,REPORT*XXXX
 */
static int hex_val(char c)
{
    if (c >= '0' && c <= '9') {
        return c - '0';
    }
    if (c >= 'A' && c <= 'F') {
        return c - 'A' + 10;
    }
    if (c >= 'a' && c <= 'f') {
        return c - 'a' + 10;
    }
    return -1;
}

static int parse_u32(const char **pp, uint32_t *out)
{
    const char *p = *pp;
    uint32_t v = 0u;
    int n = 0;

    while (*p == ' ') {
        p++;
    }
    while (*p >= '0' && *p <= '9') {
        v = v * 10u + (uint32_t)(*p - '0');
        p++;
        n++;
    }
    if (n == 0) {
        return 0;
    }
    *out = v;
    *pp = p;
    return 1;
}

int proto_parse(const char *line, cmd_t *cmd)
{
    const char *p;
    const char *star;
    char        body[PROTO_MAX_LEN];
    uint16_t    n;
    uint16_t    crc_calc;
    int         crc_given = -1;

    if (line == NULL || cmd == NULL) {
        return 0;
    }
    memset(cmd, 0, sizeof(*cmd));

    /* 取 '#' 或 '$' 开头，截到行尾 */
    p = strchr(line, '$');
    if (p == NULL) {
        p = strchr(line, '#');
    }
    if (p == NULL) {
        return 0;
    }
    n = 0u;
    while (p[n] && p[n] != '\r' && p[n] != '\n' && n < (PROTO_MAX_LEN - 1u)) {
        body[n] = p[n];
        n++;
    }
    body[n] = '\0';

    /* 校验 CRC（有就校验，没有也接受，方便手工用串口助手调试） */
    star = strchr(body, '*');
    if (star != NULL && (star + 5) <= (body + n)) {
        int h1 = hex_val(star[1]);
        int h2 = hex_val(star[2]);
        int h3 = hex_val(star[3]);
        int h4 = hex_val(star[4]);
        if (h1 >= 0 && h2 >= 0 && h3 >= 0 && h4 >= 0) {
            crc_given = (h1 << 12) | (h2 << 8) | (h3 << 4) | h4;
        }
        body[star - body] = '\0';
        n = (uint16_t)(star - body);
    }
    if (crc_given >= 0) {
        crc_calc = proto_crc16(body, n);
        if ((int)crc_calc != crc_given) {
            LOG_W("crc mismatch: got %04X calc %04X", crc_given, crc_calc);
            return 0;
        }
    }

    /* $CMD,<verb>,<args...> */
    if (strncmp(body, "$CMD,", 5) != 0) {
        return 0;
    }
    p = body + 5;

    if (strncmp(p, "SCAN", 4) == 0) {
        cmd->cmd = CMD_SCAN_NOW;
        return 1;
    }
    if (strncmp(p, "REPORT", 6) == 0) {
        cmd->cmd = CMD_REPORT_NOW;
        return 1;
    }
    if (strncmp(p, "THR,", 4) == 0) {
        uint32_t v;
        p += 4;
        if (parse_u32(&p, &v)) {
            cmd->cmd = CMD_SET_THR;
            cmd->arg8 = (uint8_t)CLAMP(v, 1u, 15u);
            return 1;
        }
        return 0;
    }
    if (strncmp(p, "PERIOD,", 7) == 0) {
        uint32_t v;
        p += 7;
        if (parse_u32(&p, &v)) {
            cmd->cmd = CMD_SET_PERIOD;
            cmd->arg16 = (uint16_t)CLAMP(v, 10u, 3600u);
            return 1;
        }
        return 0;
    }
    if (strncmp(p, "WLADD,", 6) == 0) {
        uint32_t f, lo, hi;
        p += 6;
        if (parse_u32(&p, &f)) {
            cmd->cmd = CMD_WL_ADD;
            cmd->arg16 = (uint16_t)f;
            cmd->arg8 = 0u;
            if (*p == ',') {
                p++;
                if (parse_u32(&p, &lo) && parse_u32(&p, &hi)) {
                    /* 用 arg8 只能带一个字节，这里把上下限压成"低 4 位 / 高 4 位" */
                    cmd->arg8 = (uint8_t)(((lo & 0x0Fu) << 4) | (hi & 0x0Fu));
                }
            }
            return 1;
        }
        return 0;
    }
    if (strncmp(p, "WLDEL,", 6) == 0) {
        uint32_t f;
        p += 6;
        if (parse_u32(&p, &f)) {
            cmd->cmd = CMD_WL_DEL;
            cmd->arg16 = (uint16_t)f;
            return 1;
        }
        return 0;
    }
    if (strncmp(p, "TIME,", 5) == 0) {
        uint32_t v;
        p += 5;
        if (parse_u32(&p, &v) && v > 1600000000u) {
            cmd->cmd = CMD_SET_TIME;
            cmd->ts  = v;              /* 32 位时间戳借用 cmd.ts 字段 */
            return 1;
        }
        return 0;
    }
    if (strncmp(p, "STATUS", 6) == 0) {
        cmd->cmd = CMD_GET_STATUS;
        return 1;
    }
    if (strncmp(p, "CAND", 4) == 0) {
        uint32_t v;
        cmd->cmd = CMD_GET_CAND;
        cmd->arg8 = 0u;
        p += 4;
        if (*p == ',') {
            p++;
            if (parse_u32(&p, &v)) {
                cmd->arg8 = (uint8_t)CLAMP(v, 10u, 100u);
            }
        }
        return 1;
    }
    if (strncmp(p, "LIST", 4) == 0) {
        cmd->cmd = CMD_WL_LIST;
        return 1;
    }
    /* ---- 建库三件套 + 落盘：上位机按钮发的就是这几条 ---- */
    if (strncmp(p, "BUILD", 5) == 0) {
        cmd->cmd = CMD_BUILD_MODE;
        return 1;
    }
    if (strncmp(p, "COMMIT", 6) == 0) {
        uint32_t v;
        cmd->cmd = CMD_COMMIT_WL;
        cmd->arg8 = FM_WLB_MIN_HITS_PCT;
        p += 6;
        if (*p == ',') {
            p++;
            if (parse_u32(&p, &v)) {
                cmd->arg8 = (uint8_t)CLAMP(v, 10u, 100u);
            }
        }
        return 1;
    }
    if (strncmp(p, "WSAVE", 5) == 0) {
        cmd->cmd = CMD_WL_SAVE;
        return 1;
    }
    if (strncmp(p, "WLCLEAR", 7) == 0) {
        cmd->cmd = CMD_WL_CLEAR;
        return 1;
    }

    LOG_W("unknown command: %s", p);
    return 0;
}
