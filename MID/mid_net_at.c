/*
 * mid_net_at.c —— 上报节拍
 * ============================================================================
 * 三路数据：
 *   心跳  每 30s 一条，用来让上位机知道"节点还活着"；
 *   频谱  每 5min（或收到 REPORT 命令）一条；
 *   告警  一旦产生立刻发，发不出去进缓存，恢复后按序号补传。
 * ============================================================================
 */
#define LOG_TAG "NET"

#include <string.h>

#include "mid_net_at.h"
#include "mid_proto.h"
#include "bsp_esp8266.h"
#include "mid_time.h"
#include "os_port.h"
#include "fmt.h"
#include "log.h"

#if !FM_ENABLE_NET
/* 关掉网络时的空实现：工程照样编译、照样运行，只是不联网 */
int net_init(void) { return APP_OK; }
void net_poll(void) { }
int net_is_up(void) { return 0; }
const char *net_state_str(void) { return "DISABLED"; }
int net_send_alarm(const alarm_t *a) { (void)a; return APP_ERR_UNSUP; }
int net_send_spec(const spectrum_t *s) { (void)s; return APP_ERR_UNSUP; }
void net_request_spec(void) { }
int net_sync_time(void) { return APP_ERR_UNSUP; }
int net_send_text(const char *line) { (void)line; return APP_ERR_UNSUP; }
void net_set_cmd_cb(net_cmd_cb_t cb) { (void)cb; }
void net_stat(net_stat_t *out) { if (out) { memset(out, 0, sizeof(*out)); } }

#else   /* FM_ENABLE_NET */

static uint16_t     s_seq;
static uint32_t     s_last_hb;
static uint32_t     s_last_spec;
static uint32_t     s_last_spec_ts;   /* 上一次已发的频谱快照 ts（新扫描完成即重发）*/
static uint8_t      s_spec_pending;
static net_cmd_cb_t s_cmd_cb;

typedef struct {
    alarm_t  item;
    uint8_t  used;
} net_cache_slot_t;

static net_cache_slot_t s_cache[FM_NET_CACHE_LEN];
static uint16_t         s_cache_n;

static net_stat_t s_stat;



/* TXT 行队列：深度 12 × 64B，够一次 CAND 表的前几行；满了就丢并计数 */
#define NET_TXT_LEN   64u
#define NET_TXT_Q     20u
typedef struct { char s[NET_TXT_LEN]; } net_txt_t;
static os_queue_t s_txt_q;

/* 告警待发队列：判定任务只把告警丢进来，由 NET 任务在 net_poll 里发。
 * 判定任务里直接调 esp_send 会和 NET 任务的 esp_poll 抢同一个 UART/状态机，
 * 实测 ALARM 的 EVT 帧就是这么发丢/发坏的（上位机 EVT=0、CRC 错 4）。
 * 这里用静态小数组而不是 FreeRTOS 队列：运行时堆只剩 ~200B，
 * 再建一个队列会 mem 失败；数组只占几十字节 .bss。 */
#define NET_PEND_Q  4u
static alarm_t s_pend[NET_PEND_Q];
static uint8_t s_pend_n;

/* ------------------------------------------------------------ 发送封装 */
static int send_frame(char *buf, uint16_t len)
{
    int rc;

    if (len == 0u) {
        return APP_ERR;
    }
    rc = esp_send((const uint8_t *)buf, (uint16_t)(len - 1u));  /* 去掉结尾 0 */
    if (rc == APP_OK) {
        s_stat.sent_ok++;
    } else {
        s_stat.sent_fail++;
    }
    return rc;
}

static int send_hb(void)
{
    /* 静态：send_hb 会被内联进 net_poll，这 320 字节缓冲会一直挂在
     * net_poll 的栈帧里（和 esp_poll 的 LOG 叠加后超过 NET 的任务栈）。
     * 只在 NET 任务里调用，不会有并发。 */
    static char buf[PROTO_MAX_LEN];
    uint16_t n = proto_pack_hb(buf, sizeof(buf), s_seq++);
    return send_frame(buf, n);
}

static int send_spec_now(const spectrum_t *s)
{
    char buf[PROTO_MAX_LEN];
    uint16_t n = proto_pack_spec(buf, sizeof(buf), s, s_seq++);
    return send_frame(buf, n);
}

/* ------------------------------------------------------------ 缓存 */
static void cache_put(const alarm_t *a)
{
    uint16_t i;

    /* 同一频点只留最新的一条，避免刷屏式重复 */
    for (i = 0; i < FM_NET_CACHE_LEN; i++) {
        if (s_cache[i].used && s_cache[i].item.freq == a->freq) {
            s_cache[i].item = *a;
            return;
        }
    }
    for (i = 0; i < FM_NET_CACHE_LEN; i++) {
        if (!s_cache[i].used) {
            s_cache[i].item = *a;
            s_cache[i].used = 1u;
            s_cache_n++;
            s_stat.cached = s_cache_n;
            return;
        }
    }
    /* 满了：丢最旧的一条（下标 0 是最早的） */
    for (i = 1; i < FM_NET_CACHE_LEN; i++) {
        s_cache[i - 1u] = s_cache[i];
    }
    s_cache[FM_NET_CACHE_LEN - 1u].item = *a;
    s_cache[FM_NET_CACHE_LEN - 1u].used = 1u;
    s_stat.dropped++;
    LOG_W("net cache full, drop oldest (total drop=%lu)",
          (unsigned long)s_stat.dropped);
}

static void cache_flush(void)
{
    uint16_t i;

    for (i = 0; i < FM_NET_CACHE_LEN; i++) {
        if (!s_cache[i].used) {
            continue;
        }
        if (net_send_alarm(&s_cache[i].item) == APP_OK) {
            s_cache[i].used = 0u;
            if (s_cache_n) {
                s_cache_n--;
            }
        } else {
            break;                      /* 还是发不出去，等下一拍 */
        }
    }
    s_stat.cached = s_cache_n;
}

/* ------------------------------------------------------------ 初始化 */
int net_init(void)
{
    memset(&s_stat, 0, sizeof(s_stat));
    memset(s_cache, 0, sizeof(s_cache));
    s_cache_n = 0u;
    s_seq = 0u;
    s_last_hb = 0u;
    s_last_spec = 0u;
    s_last_spec_ts = 0u;
    s_spec_pending = 1u;
    s_cmd_cb = NULL;
    if (s_txt_q == NULL) {
        s_txt_q = os_queue_create(sizeof(net_txt_t), NET_TXT_Q);
    }
    s_pend_n = 0u;
    (void)esp_init();
    return APP_OK;
}

void net_set_cmd_cb(net_cmd_cb_t cb)
{
    s_cmd_cb = cb;
}

int net_is_up(void)
{
    return esp_is_online();
}

const char *net_state_str(void)
{
    return esp_state_str();
}

void net_stat(net_stat_t *out)
{
    if (out) {
        *out = s_stat;
    }
}

/* ------------------------------------------------------------ 上报接口 */
int net_send_alarm(const alarm_t *a)
{
    uint32_t st;

    if (a == NULL) {
        return APP_ERR_PARAM;
    }
    /* 只入队，不在调用者（JUDGE 任务）里碰 UART：
     * 真正打包发送放到 NET 任务的 net_poll → flush_alarms 里做。
     * 之前 JUDGE 直接 esp_send 会和 NET 任务同时读写 USART2/状态机，
     * 实测导致 ALARM 的 EVT 帧丢失/CRC 错（上位机 EVT=0）。 */
    st = os_enter_critical();
    if (s_pend_n < NET_PEND_Q) {
        s_pend[s_pend_n++] = *a;
        os_exit_critical(st);
        return APP_OK;
    }
    os_exit_critical(st);
    cache_put(a);              /* 待发队列满：兜底进断网缓存，避免丢告警 */
    return APP_ERR_BUSY;
}

/* 把待发告警队列在 NET 任务里逐条发出（每帧等 SEND OK 后再发下一条） */
static void flush_alarms(void)
{
    static char buf[PROTO_MAX_LEN];
    alarm_t  a;
    uint16_t n;
    uint32_t st;

    for (;;) {
        st = os_enter_critical();
        if (s_pend_n == 0u) {
            os_exit_critical(st);
            break;
        }
        a = s_pend[0];             /* 取出队头；期间新告警只会追加在队尾 */
        os_exit_critical(st);

        n = proto_pack_alarm(buf, sizeof(buf), &a, s_seq++);
        if (send_frame(buf, n) != APP_OK) {
            break;                  /* 发不出去：留在队头，下一拍再试 */
        }

        st = os_enter_critical();
        if (s_pend_n > 1u) {
            memmove(s_pend, s_pend + 1,
                    (size_t)(s_pend_n - 1u) * sizeof(alarm_t));
        }
        s_pend_n--;
        os_exit_critical(st);
    }
}

int net_send_spec(const spectrum_t *s)
{
    if (s == NULL) {
        return APP_ERR_PARAM;
    }
    if (!esp_is_online()) {
        s_spec_pending = 1u;
        return APP_ERR_IO;
    }
    return send_spec_now(s);
}

void net_request_spec(void)
{
    s_spec_pending = 1u;
}

int net_sync_time(void)
{
    /* ESP8266 的 SNTP：先开，再查。
     * 这里只做"发指令 + 由 mid_net_at 在收到回包时解析"的简化实现：
     * 目前版式里 CIPSNTPTIME? 返回 "+CIPSNTPTIME:Mon Dec  8 10:00:00 2025"，
     * 需要完整日历换算，交由上位机下发真实时间更简单可靠（见 README）。 */
    return APP_ERR_UNSUP;
}

/* 解析下行：DATA 或 CMD 帧 */
static void handle_rx(const uint8_t *p, uint16_t n)
{
    /* 静态：handle_rx 会被内联进 net_poll，这 320 字节行缓冲会把 net_poll 的
     * 栈帧顶到 556 字节（再加 esp_poll 和 LOG 就超过 NET 的 960B 栈）。
     * 只在 NET 任务里调用，不会有并发。 */
    static char line[PROTO_MAX_LEN];
    cmd_t cmd;

    if (n >= sizeof(line)) {
        n = (uint16_t)(sizeof(line) - 1u);
    }
    memcpy(line, p, n);
    line[n] = '\0';

    if (proto_parse(line, &cmd)) {
        s_stat.rx_cmd++;
        LOG_I("cmd %u arg8=%u arg16=%u", cmd.cmd, cmd.arg8, cmd.arg16);
        if (s_cmd_cb) {
            s_cmd_cb(&cmd);
        }
    }
}

int net_send_text(const char *line)
{
    net_txt_t item;

    if (line == NULL) {
        return APP_ERR_PARAM;
    }
    if (s_txt_q == NULL) {
        return APP_ERR;
    }
    (void)fmt_strcpy(item.s, sizeof(item.s), line);
    if (os_queue_put(s_txt_q, &item, 0u) != 0) {
        s_stat.dropped++;
        return APP_ERR_BUSY;
    }
    return APP_OK;
}

/* 把排队的文本行按 TXT 帧发出去（在 net_poll 里调用） */
static void flush_text(void)
{
    /* 同上：这两个缓冲会被内联进 net_poll 的栈帧，放静态区。
     * 只在 NET 任务里调用，不会有并发。 */
    static net_txt_t item;
    static char      buf[PROTO_MAX_LEN];
    uint16_t  n;

    while (os_queue_get(s_txt_q, &item, 0u) == 0) {
        n = proto_pack_text(buf, sizeof(buf), item.s, s_seq++);
        if (send_frame(buf, n) != APP_OK) {
            /* 取出来的那一行要放回去，否则就丢了 */
            (void)os_queue_put(s_txt_q, &item, 0u);
            break;
        }
    }
}

/* ------------------------------------------------------------ 节拍 */
void net_poll(void)
{
    uint8_t  rx[160];
    uint16_t n;
    uint32_t now = os_millis();
    extern spectrum_t *app_peek_spectrum(void);

    esp_poll();

    while ((n = esp_recv(rx, sizeof(rx))) > 0u) {
        LOG_D("rx %u bytes", n);
        handle_rx(rx, n);
    }

    if (!esp_is_online()) {
        return;
    }

    /* 先把排队的文本回显发掉（STATUS / CAND 的回复） */
    flush_text();

    /* 重连后第一件事：把攒着的告警补传掉 */
    cache_flush();

    /* 判定任务投递过来的告警（正常实时路径）以及上面补传的缓存告警，统一在这里发 */
    flush_alarms();

    if (s_last_hb == 0u || (now - s_last_hb) >= FM_NET_HB_MS) {
        s_last_hb = now;
        (void)send_hb();
        s_stat.last_hb_ms = now;
    }

    {
        spectrum_t *s = app_peek_spectrum();
        /* 有新扫描结果（ts 变了）就立刻发一帧 SPEC，让上位机瀑布图/CSV
         * 做到"每轮一行"；另外保留 5 分钟兜底心跳式的周期发送。 */
        if (s != NULL &&
            (s_spec_pending || s_last_spec == 0u ||
             s->ts != s_last_spec_ts ||
             (now - s_last_spec) >= FM_NET_SPEC_MS)) {
            s_last_spec = now;
            if (send_spec_now(s) == APP_OK) {
                s_spec_pending = 0u;
                s_last_spec_ts = s->ts;
                s_stat.last_spec_ms = now;
            }
        }
    }
}

#endif /* FM_ENABLE_NET */
