/*
 * app_config.h —— 全工程唯一的参数中心（single source of truth）
 * ============================================================================
 * 规矩（组长定的，评审时逐条查）：
 *   1. 任何 .c 里不许出现"魔法数字"，要调参数一律来这里加宏；
 *   2. 本文件只有组长（成员B）能改，改完必须通知全组重新编译；
 *   3. 每个宏后面都写了单位和取值范围，别猜。
 *
 * 功能裁剪（0/1）：
 *   把某个模块置 0，对应 .c 里的实现会被空桩替代，工程照样编过、照样能烧，
 *   只是那条功能不出来。别人改代码时最怕"少个文件编不过"，这条就是防它的。
 * ============================================================================
 */
#ifndef APP_CONFIG_H
#define APP_CONFIG_H

/* ---------------------------------------------------------------- 版本 */
#define FM_FW_VERSION           "1.0.0"
#define FM_HW_VERSION           "F103C8+5767"

/* ------------------------------------------------- 功能裁剪开关 0/1 */
#define FM_ENABLE_OLED          1   /* 0.96" OLED 显示     */
#define FM_ENABLE_KEY           1   /* 按键 PB0/PB1        */
#define FM_ENABLE_AUDIO         0   /* ADC 音频取证（需 SD）*/
#define FM_ENABLE_SD            0   /* 本项目不使用 SD 卡（1GB 卡不参与实验） */
#define FM_ENABLE_NET           1   /* ESP8266 上报        */
#define FM_ENABLE_CONSOLE       1   /* 串口命令行          */
#define FM_ENABLE_WDG           1   /* 独立看门狗（调试时可置 0 关掉）*/
#define FM_USE_IF_FINGERPRINT   0   /* IF 频偏判据：需实测标定阈值后置 1 */

/* 硬件在环仿真（无模块时先用假数据跑通链路） */
#define FM_USE_MOCK_TEA         0   /* 1=TEA5767 用查表假数据 */
#define FM_USE_MOCK_ESP         0   /* 1=ESP8266 用假状态机   */

/* --------------------------------------------- 频段与扫描（单位 0.1MHz） */
#define FM_FREQ_MIN             875u    /* 87.5 MHz                     */
#define FM_FREQ_MAX             1080u   /* 108.0 MHz                    */
#define FM_POINTS               (FM_FREQ_MAX - FM_FREQ_MIN + 1u)  /* 206 */
#define FM_DWELL_MS             20u     /* 每点驻留，等 AGC 稳定         */
#define FM_SAMPLES_PER_POINT    3u      /* 每点读 3 次取中值             */
#define FM_SCAN_PERIOD_S        30u     /* 全频段扫描周期（默认 30s；单轮约 4.5s）*/
#define FM_FAST_PERIOD_S        60u     /* 告警频段加密巡检 1 min        */
#define FM_FINE_STEP_KHZ        25u     /* 可疑点微调复扫步进            */
#define FM_FINE_SPAN_KHZ        100u    /* 可疑点复扫半宽 ±100 kHz        */

/* -------------------------------------------------------- 判决阈值 */
#define FM_NOISE_FLOOR_PCT      30u     /* 噪声底取 30% 分位             */
#define FM_THR_MARGIN           4u      /* 门限 = 噪声底 + 4 级          */
#define FM_ALARM_THRESHOLD      4u      /* 风险分 ≥ 4 出告警（单条主判据即可触发）*/
#define FM_HIT_NEEDED           3u      /* 连续 3 轮命中才升级 ALARM     */
#define FM_HIT_CLEAR            5u      /* 连续 5 轮未命中才 CLOSED      */
#define FM_LEVEL_JUMP           4u      /* 高于白名单上限 4 级 = 突变    */
#define FM_IF_OFFSET_MAX        6u      /* IF 计数偏差门限               */
#define FM_WLB_MIN_HITS_PCT     60u     /* 建库：至少 60% 轮次出现过才算台 */
#define FM_WLB_MIN_ROUNDS       6u      /* 建库：少于 6 轮不许提交        */
#define FM_NIGHT_START_H        0u      /* 夜间时段起 00:00              */
#define FM_NIGHT_END_H          5u      /* 夜间时段止 05:00              */
/* 上位机发的是 UTC Unix 时间；本地时区 = UTC+8。
 * 之前的 mid_time_hour() 直接用 UTC 小时，导致北京时间中午 12 点被算成
 * 凌晨 4 点（候选表 day=0 night=1 就是这么来的）。 */
#define FM_TZ_OFFSET_H          8u

/* ------------------------------------------------------------ 容量 */
#define FM_WL_MAX               40u     /* 白名单最多 40 条 × 16B = 640B */
#define FM_ALARM_Q_LEN          8u
#define FM_CMD_Q_LEN            4u
#define FM_LOG_PAGES            6u      /* 6 页 × 64 条 × 16B = 384 条    */
#define FM_LOG_REC_PER_PAGE     64u
#define FM_NET_CACHE_LEN        24u    /* 断网缓存条数                  */
#define FM_AUDIO_CHUNK          512u    /* 音频分片字节                  */
#define FM_AUDIO_SECONDS        10u     /* 单次取证时长                  */

/* -------------------------------------------------- 内部 Flash 布局 */
#define FM_FLASH_DATA_BASE      0x0800E000u   /* 数据区起点（链接脚本已保留）*/
#define FM_FLASH_PAGE_SIZE      1024u
#define FM_WL_PAGE_A            0x0800E000u   /* 白名单 A 页                */
#define FM_WL_PAGE_B            0x0800E400u   /* 白名单 B 页                */
#define FM_LOG_PAGE_BASE        0x0800E800u   /* 日志 6 页                  */

/* ------------------------------------------------------------ 引脚 */
#define FM_PIN_LED_RUN          13u     /* PC13 心跳 1Hz                  */
#define FM_PIN_LED_ALARM        5u      /* PB5  告警常亮                  */
#define FM_PIN_KEY1             0u      /* PB0  短按切页                  */
#define FM_PIN_KEY2             1u      /* PB1  短按立即扫描              */
#define FM_PIN_I2C_SCL          6u      /* PB6  I2C1 SCL → TEA5767        */
#define FM_PIN_I2C_SDA          7u      /* PB7  I2C1 SDA → TEA5767        */
#define FM_PIN_OLED_SCL         8u      /* PB8  软件 I2C → OLED           */
#define FM_PIN_OLED_SDA         9u      /* PB9  软件 I2C → OLED           */
#define FM_PIN_ESP_RST          12u     /* PB12 → ESP8266 RST（可选：RST 直接接 3V3 也可） */
#define FM_PIN_ESP_CHPD         13u     /* PB13 → ESP8266 CH_PD（可选：CH_PD 直接接 3V3 也可） */
#define FM_PIN_SD_CS            4u      /* PA4  SD 片选                   */
#define FM_PIN_ADC_AUDIO        1u      /* PA1  ADC1_IN1 音频输入         */

/* -------------------------------------------------- 外设地址与速率 */
#define FM_TEA5767_ADDR         0x60u   /* 7 位地址                       */
#define FM_OLED_ADDR            0x3Cu   /* 7 位地址                       */
#define FM_I2C_SPEED_HZ         100000u
#define FM_ESP_BAUD             115200u
#define FM_DEBUG_BAUD           115200u
#define FM_ADC_SAMPLE_HZ        8000u   /* 音频采样率（取证用）            */

/* ------------------------------------------------------------ 任务 */
/* 优先级：数值越大越高。扫描最高（数据错了整条链都错），显示最低。 */
#define FM_TASK_SCAN_PRIO       4
/* 扫描任务里会调用 LOG_W（log_printf 帧 ~336B + fmt_vsnprintf ~168B），
 * mid_scan_run 自身还有几十字节局部变量，176 字(704B) 余量太小，
 * 留 208 字(832B)。 */
#define FM_TASK_SCAN_STACK      208u
#define FM_TASK_JUDGE_PRIO      3
/* 判定任务栈上有 spectrum_t + alarm_t[4]（~290B 局部），告警时还会走
 * net_send_alarm（栈上有 320B 打包缓冲）→ esp_send 提示符等待 → 行解析，
 * 最坏 ~1140B。256 字(1024B) 会被打穿，留 320 字(1280B)。 */
#define FM_TASK_JUDGE_STACK      320u
#define FM_TASK_NET_PRIO        2
/* NET 的调用链最深：net_poll → esp_poll → LOG_*（log_printf 336B + fmt 168B）。
 * 240 字(960B) 会被 592+88+504 打穿，留到 352 字(1408B)。 */
#define FM_TASK_NET_STACK      352u
#define FM_TASK_AUDIO_PRIO      2
/* 任务里任何一条 LOG_* 的调用链实测深 ~500B（log_printf 行缓冲 + fmt_vsnprintf
 * + emit_number），AUDIO 自己还有 ~24B 帧，160 字(640B) 不够。 */
#define FM_TASK_AUDIO_STACK      208u
#define FM_TASK_UI_PRIO         1
/* UI 要跑 ui_render（OLED 刷新），还要执行串口命令行：
 * task_ui → app_console_poll(内联 exec + 各命令) → db_init → net_block_load → LOG_*
 * 这条链实测 ~1120B，176 字(704B) 必溢。留 320 字(1280B)。 */
#define FM_TASK_UI_STACK      320u
#define FM_TASK_MON_PRIO        1
/* 30s 心跳两条 LOG_I（带 5 个参数）实测 ~500B 调用链 + 40B 帧。
 * 128 字(512B) 会栈溢出，192→224 字(896B) 更稳。 */
#define FM_TASK_MON_STACK      224u

#define FM_TASK_NET_TICK_MS     100u    /* AT 状态机推进间隔              */
#define FM_TASK_UI_TICK_MS      200u    /* OLED 刷新间隔                  */
#define FM_TASK_MON_TICK_MS     1000u   /* 喂狗与统计间隔                 */

/* --------------------------------------------------------- 网络默认值 */
/* 交付前改成现场路由器的 SSID / 密码；也可用串口命令 CFG 运行时改并存入 Flash */
#define FM_NET_SSID             "FMMon"
#define FM_NET_PASS             "i9t46ack9y6f"
#define FM_NET_SERVER_IP        "10.133.96.111"
#define FM_NET_SERVER_PORT      8080u

#define FM_NET_HB_MS            30000u  /* 心跳周期                       */
#define FM_NET_SPEC_MS          300000u /* 频谱快照周期                   */
#define FM_NET_RETRY_MAX        5u      /* 重连退避次数上限（2^5=32s）     */

/* ------------------------------------------------------------ 其他 */
#define FM_UART_RX_BUF          512u    /* ESP8266 接收环形缓冲           */
#define FM_DBG_RING_BUF         512u    /* 调试串口发送环形缓冲           */
#define FM_LOG_LINE_MAX         128u    /* 单条日志最长字节               */
#define FM_CONSOLE_LINE_MAX     64u     /* 串口命令行最长字节             */
#define FM_WDG_TIMEOUT_MS       2000u   /* 独立看门狗超时                 */

#endif /* APP_CONFIG_H */
