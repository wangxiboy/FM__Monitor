/*
 * mid_proto.h —— 通信协议（固件与上位机之间唯一的契约）
 * ============================================================================
 * 帧格式（一行一帧，ASCII，便于用"网络通信助手"直接看）：
 *
 *   $FMM,<ver>,<devid>,<seq>,<ts>,<TYPE>,<payload...>*<CRC16>\r\n
 *
 *   ver     协议版本，固定 1，改字段必须升版本
 *   devid   节点号（多节点时区分）
 *   seq     帧序号 0~65535 循环，用于去重与断线补传
 *   ts      Unix 秒（未对时则为上电秒数）
 *   type    HB 心跳 / SPEC 频谱 / EVT 告警 / ACK 确认 / CFG 配置
 *   CRC16   CCCITT，覆盖从 '$' 到 '*' 之前的所有字符
 *
 * 例：
 *   $FMM,1,01,231,1733558400,SPEC,206,8,9,8,7,...,A3F1
 *   $FMM,1,01,232,1733558460,EVT,987,12,8,0x23,A3F2
 *
 * 为什么不用 JSON：20KB RAM 上解析 JSON 要 3~4KB 缓冲加一套状态机，
 * 这些字节留给音频双缓冲更值。ASCII 定长字段用 sscanf 变体就能安全解析。
 * ============================================================================
 */
#ifndef MID_PROTO_H
#define MID_PROTO_H

#include <stdint.h>
#include "common.h"

#define PROTO_VER       1u
#define PROTO_HEAD      "$FMM,"
#define PROTO_MAX_LEN   320u

/* 组帧：返回写入长度（含结尾 0），0 表示失败（容量不够） */
uint16_t proto_pack_hb(char *buf, uint16_t cap, uint16_t seq);
uint16_t proto_pack_spec(char *buf, uint16_t cap, const spectrum_t *s,
                         uint16_t seq);
uint16_t proto_pack_alarm(char *buf, uint16_t cap, const alarm_t *a,
                          uint16_t seq);
uint16_t proto_pack_ack(char *buf, uint16_t cap, uint16_t seq,
                        const char *what, int ok);

/* 解析一帧（含结尾 \r\n 或不含都可以）。返回 1=识别为命令并填 cmd。 */
int      proto_parse(const char *line, cmd_t *cmd);

/* 供单元测试/上位机对齐使用 */
uint16_t proto_crc16(const char *s, uint16_t n);

/* 文本帧：$FMM,1,01,seq,ts,TXT,<一行文字>*CRC
 * 文字里可带逗号（上位机按逗号拼回），但不要带 '*' 和换行。 */
uint16_t proto_pack_text(char *buf, uint16_t cap, const char *text,
                         uint16_t seq);


#endif /* MID_PROTO_H */
