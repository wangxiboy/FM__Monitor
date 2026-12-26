/*
 * common.h —— 全工程公共类型与常量
 * ============================================================================
 * 这里只放"跨模块传递的数据"，不放任何硬件相关的东西，也不放业务逻辑。
 * 谁要新增一个跨模块结构体，加在这里，并通知全组。
 * ============================================================================
 */
#ifndef COMMON_H
#define COMMON_H

#include <stdint.h>
#include <stddef.h>
#include <string.h>
#include "app_config.h"

/* ------------------------------------------------------------ 错误码 */
typedef enum {
    APP_OK          =  0,
    APP_ERR         = -1,   /* 通用失败           */
    APP_ERR_PARAM   = -2,   /* 参数非法           */
    APP_ERR_TIMEOUT = -3,   /* 超时               */
    APP_ERR_BUSY    = -4,   /* 忙                 */
    APP_ERR_IO      = -5,   /* 总线/设备错误      */
    APP_ERR_NOMEM   = -6,   /* 空间不足           */
    APP_ERR_CRC     = -7,   /* 校验失败           */
    APP_ERR_EMPTY   = -8,   /* 无数据             */
    APP_ERR_UNSUP   = -9,   /* 不支持             */
} app_err_t;

/* ============================================================
 * 工作模式（写在 Flash 页头 flags.bit0，掉电保留）
 * ============================================================ */
#define FM_MODE_BUILD    0u    /* 建库期：只统计，不告警 */
#define FM_MODE_MONITOR  1u    /* 监测期：正常判定告警   */

/* ------------------------------------------------------------ 小工具 */
#define ARRAY_LEN(a)        (sizeof(a) / sizeof((a)[0]))
#define BIT(n)              (1u << (n))
#define CLAMP(x, lo, hi)    (((x) < (lo)) ? (lo) : (((x) > (hi)) ? (hi) : (x)))

static inline uint8_t app_median3(uint8_t a, uint8_t b, uint8_t c)
{
    if (a > b) { uint8_t t = a; a = b; b = t; }
    if (b > c) { b = c; }
    return (a > b) ? a : b;
}

/* ============================================================
 * 一轮频谱快照
 *   rssi[i] 对应频点 FM_FREQ_MIN + i（单位 0.1MHz）
 *   双缓冲各 1 份，共 2 × 208 B
 * ============================================================ */
typedef struct {
    uint32_t ts;                        /* 扫描开始时刻（秒）            */
    uint8_t  rssi[FM_POINTS];           /* 0~15 场强等级                 */
    uint8_t  noise_floor;               /* 本轮噪声底，判定时一并算好    */
    uint8_t  valid;                     /* 1=完整一轮 0=被中断           */
} spectrum_t;

/* ============================================================
 * 白名单条目（16 B，40 条 = 640 B，一页装得下）
 *   freq 用 0.1MHz；981 就是 98.1MHz
 * ============================================================ */
typedef struct {
    uint16_t freq;          /* 0.1 MHz                                  */
    uint8_t  rssi_min;      /* 白天实测场强下限                          */
    uint8_t  rssi_max;      /* 白天实测场强上限                          */
    uint8_t  stereo;        /* 1=有立体声导频                            */
    uint8_t  t_start;       /* 允许播出起始小时 0~23                     */
    uint8_t  t_end;         /* 允许播出结束小时 0~23（含跨零点写法 t_end<t_start）*/
    uint8_t  reserved;
    char     name[8];       /* 台名，不足补 0                            */
} wl_entry_t;

/* ============================================================
 * 告警记录（16 B，环形日志与队列共用）
 * ============================================================ */
typedef enum {
    ALARM_ST_IDLE    = 0,   /* 正常                                  */
    ALARM_ST_SUSPECT = 1,   /* 已判可疑，观察中                       */
    ALARM_ST_ALARM   = 2,   /* 已告警                                */
    ALARM_ST_CLOSED  = 3,   /* 信号消失，归档                        */
} alarm_state_t;

/* 判据位图（bit 位与风险分一一对应） */
#define ALARM_R_NOT_IN_WL   BIT(0)  /* 不在白名单且高于噪声底 + 4     +3 */
#define ALARM_R_OFF_GRID    BIT(1)  /* 能量峰偏离 100kHz 栅格         +2 */
#define ALARM_R_NIGHT       BIT(2)  /* 夜间时段出现                   +1 */
#define ALARM_R_LEVEL_JUMP  BIT(3)  /* 高于白名单上限 4 级以上         +2 */
#define ALARM_R_IF_OFFSET   BIT(4)  /* IF 计数偏离，频偏指纹           +2 */
#define ALARM_R_MULTI_HIT   BIT(5)  /* 连续多轮命中                   +2 */

/* 告警状态机按 0.2 MHz 通道跟踪：93.3/93.4 是同一通道（平顶两 bin 抖动不拆状态） */
#define FM_ALARM_CH         ((FM_POINTS + 1u) / 2u)

typedef struct {
    uint32_t ts;            /* 首次发现时刻（秒）                        */
    uint16_t freq;          /* 可疑频点 0.1MHz                           */
    uint8_t  rssi;          /* 触发时场强                                */
    uint8_t  score;         /* 风险分 0~12                               */
    uint8_t  reason;        /* ALARM_R_xxx 位图                          */
    uint8_t  state;         /* alarm_state_t                             */
    uint16_t seq;           /* 自增序号，用于断线补传与去重              */
    uint32_t audio_off;     /* WAV 在卡上的偏移，0=无音频                */
} alarm_t;

/* ============================================================
 * 下行命令（8 B）
 * ============================================================ */
typedef enum {
    CMD_NONE        = 0,
    CMD_SCAN_NOW    = 1,    /* 立即扫一轮                              */
    CMD_SET_THR     = 2,    /* arg8 = 新门限                            */
    CMD_WL_ADD      = 3,    /* arg16 = 频点 0.1MHz                      */
    CMD_WL_DEL      = 4,    /* arg16 = 频点                             */
    CMD_WL_LIST     = 5,
    CMD_SET_PERIOD  = 6,    /* arg16 = 扫描周期（秒）                   */
    CMD_NET_CONFIG  = 7,    /* 重新配网                                */
    CMD_REPORT_NOW  = 8,    /* 立即上报一次频谱                        */
    CMD_SET_TIME    = 9,    /* 上位机下发 Unix 时间（放 arg 用 cmd.ts）  */
    CMD_BUILD_MODE  = 10,   /* 进入建库模式（清空统计、停止告警）        */
    CMD_COMMIT_WL   = 11,   /* 提交候选台为白名单并切到监测模式          */
    CMD_WL_SAVE     = 12,   /* 把当前 RAM 白名单落盘                     */
    CMD_WL_CLEAR    = 13,   /* 清空白名单（RAM）                         */
    CMD_GET_STATUS  = 14,   /* 请求状态报告（回 TXT 帧）                 */
    CMD_GET_CAND    = 15,   /* 请求候选表（回 TXT 帧）                   */
    CMD_MONITOR_MODE = 16,  /* 不重建库，直接用现有白名单进监测模式      */
    CMD_SET_HITS    = 17,   /* arg8 = 连中几轮升级 ALARM（1~9）          */
} cmd_id_t;

typedef struct {
    uint8_t  cmd;
    uint8_t  arg8;
    uint16_t arg16;
    uint32_t ts;
} cmd_t;

/* ============================================================
 * 事件位（事件组）
 * ============================================================ */
#define EVT_SWEEP_DONE      BIT(0)  /* 一轮扫描完成                     */
#define EVT_SCAN_REQ        BIT(1)  /* 请求立即扫描                     */
#define EVT_NET_UP          BIT(2)  /* 网络已连接                       */
#define EVT_NET_DOWN        BIT(3)  /* 网络断开                         */
#define EVT_ALARM_NEW       BIT(4)  /* 有新告警                         */
#define EVT_CFG_CHANGED     BIT(5)  /* 配置已变更                       */
#define EVT_ALL             (0x3Fu)

/* ============================================================
 * 时间：全工程统一用"秒"做时间戳，用 os_millis 做节拍
 * ============================================================ */
#define FM_FREQ_TO_MHZ(f)   ((f) / 10u)
#define FM_FREQ_FRAC(f)     ((f) % 10u)

#endif /* COMMON_H */
