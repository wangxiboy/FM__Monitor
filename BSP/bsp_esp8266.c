/*
 * bsp_esp8266.c —— AT 指令状态机
 * ============================================================================
 * 核心思想：任何一步都不许"发完就死等"。发完立刻返回，由 esp_poll() 推动状态。
 * 这样即使 WiFi 卡住 15 秒，扫描任务和判定任务照常跑。
 *
 * 状态迁移：
 *   RESET ──800ms──► WAIT_AT ──"OK"──► JOIN ──"WIFI GOT IP"──► TCP
 *     ▲                 │ 2s 超时(先试 9600)      │ FAIL             │ ERROR
 *     │                 └──► BACKOFF              ▼                  ▼
 *     └────────────────────────────────────── BACKOFF ◄──────────────┘
 *                                                │ 2/4/8/16/32s
 *                                                └──► WAIT_AT
 *   ONLINE ──"CLOSED"/对端断开──► BACKOFF
 * ============================================================================
 */
#define LOG_TAG "ESP"

#include <string.h>

#include "bsp_esp8266.h"
#include "hw_port.h"
#include "os_port.h"
#include "fmt.h"
#include "log.h"

/* ---------------- 内部缓冲 ---------------- */
#define ESP_LINE_MAX     128u
#define ESP_IPD_MAX      256u

/* 解析出的事件位 */
#define EV_OK            BIT(0)
#define EV_GOT_IP        BIT(1)
#define EV_CONNECT       BIT(2)
#define EV_FAIL          BIT(3)
#define EV_CLOSED        BIT(4)
#define EV_READY         BIT(5)

static char        s_line[ESP_LINE_MAX];
static uint16_t    s_line_len;

static esp_state_t s_st;
static uint32_t    s_t0;
static uint8_t     s_tries;
static uint32_t    s_baud;
static uint32_t    s_evt;
static uint32_t    s_last_rx;       /* 最近一次收到任何字节的时刻 */
static uint32_t    s_last_tx_ok;    /* 最近一次发送成功的时刻     */

static char        s_ssid[24];
static char        s_pass[24];
static char        s_ip[20];
static uint16_t    s_port;

static uint8_t     s_ipd[ESP_IPD_MAX];
static uint16_t    s_ipd_len;
static uint16_t    s_ipd_want;          /* >0 表示正在按长度收 +IPD 正文 */
static uint8_t     s_ipd_ready;
static uint8_t     s_send_ok;           /* 收到 "SEND OK"（esp_send 同步等待用） */

static esp_stat_t  s_stat;

/* ------------------------------------------------------------ 工具 */
static uint32_t since(void)
{
    return os_millis() - s_t0;
}

static void enter(esp_state_t st)
{
    s_st   = st;
    s_t0   = os_millis();
    s_tries = 0u;
}

static uint32_t evt_take(void)
{
    uint32_t e = s_evt;
    s_evt = 0u;
    return e;
}

static void send_at(const char *cmd)
{
#if FM_USE_MOCK_ESP
    (void)cmd;
#else
    (void)hw_uart_write(HW_UART_WIFI, (const uint8_t *)cmd,
                        (uint32_t)strlen(cmd));
#endif
    LOG_D(">> %s", cmd);
}

/* 不区分大小写的子串查找 */
static int line_has(const char *line, const char *kw)
{
    uint16_t i;
    uint16_t j;

    for (i = 0; line[i]; i++) {
        for (j = 0; kw[j]; j++) {
            char c = line[i + j];
            if (c == '\0') {
                return 0;
            }
            if (c >= 'A' && c <= 'Z') {
                c = (char)(c - 'A' + 'a');
            }
            if (c != kw[j]) {
                break;
            }
        }
        if (!kw[j]) {
            return 1;
        }
    }
    return 0;
}

/* ------------------------------------------------------------ 行解析 */
static void esp_on_line(const char *line)
{
    LOG_D("<< %s", line);

    if (line_has(line, "wifi got ip")) {
        s_evt |= EV_GOT_IP;
    }
    if (line_has(line, "ready")) {
        /* 只有模块上电报的 "ready" 才算重启标志，不能和 "OK" 混用：
         * "SEND OK" 也含 ok，之前把它当 EV_READY 会让 ONLINE 态每发一帧
         * 就误判"模块重启"并重连（TXT 一行隔 5 秒才到就是这么来的）。 */
        s_evt |= EV_READY;
    }
    if (line_has(line, "ok")) {
        s_evt |= EV_OK;
    }
    if (line_has(line, "send ok")) {
        s_send_ok = 1u;
    }
    if (line_has(line, "connect")) {
        s_evt |= EV_CONNECT;
    }
    if (line_has(line, "closed") || line_has(line, "link is not valid")) {
        s_evt |= EV_CLOSED;
    }
    if (line_has(line, "fail") || line_has(line, "error")) {
        s_evt |= EV_FAIL;
        s_stat.errors++;
    }
}

/* 把字节流切成行；"+IPD,<n>:" 之后转入定长接收，正文可能是二进制 */
static void feed_bytes(const uint8_t *data, uint16_t n)
{
    uint16_t i;

    s_last_rx = os_millis();

    for (i = 0; i < n; i++) {
        uint8_t c = data[i];

        if (s_ipd_want) {
            if (s_ipd_len < ESP_IPD_MAX) {
                s_ipd[s_ipd_len++] = c;
            }
            if (--s_ipd_want == 0u) {
                s_ipd_ready = 1u;
                LOG_D("ipd %u bytes", s_ipd_len);
            }
            continue;
        }

        if (c == '\r') {
            continue;
        }
        if (c == '\n') {
            if (s_line_len) {
                s_line[s_line_len] = '\0';
                if (line_has(s_line, "+ipd,")) {
                    const char *p = s_line;
                    uint16_t len = 0;
                    while (*p && *p != ',') {
                        p++;
                    }
                    if (*p == ',') {
                        p++;
                        while (*p >= '0' && *p <= '9') {
                            len = (uint16_t)(len * 10u + (uint16_t)(*p - '0'));
                            p++;
                        }
                    }
                    if (len && len <= ESP_IPD_MAX) {
                        s_ipd_len  = 0u;
                        s_ipd_want = len;
                        s_line_len = 0u;
                        continue;
                    }
                }
                esp_on_line(s_line);
            }
            s_line_len = 0u;
            continue;
        }
        /* ESP-AT 的收包格式是 "+IPD,<len>:<数据>"（单连接）或
         * "+IPD,<id>,<len>:<数据>"（多连接），数据紧跟 ':' 后面、不等换行。
         * 之前的代码只在 '\n' 处检查 +IPD 行，结果整条命令连同尾部 \r\n 被当成
         * 了"+IPD 头"，然后又去等 len 个字节，永远收不到 —— 所以上位机发来的
         * $CMD 帧一条都没解析出来（TXT 计数一直是 0，STATUS 也没有回显）。
         * 这里一看到 ':' 就判断当前积累的行是不是 +IPD 头，是的话立刻切到
         * 定长接收。 */
        if (c == ':' && s_line_len > 0u) {
            s_line[s_line_len] = '\0';
            if (line_has(s_line, "+ipd,")) {
                const char *p = s_line;
                uint16_t len = 0;
                while (*p != '\0' && *p != ',') {
                    p++;
                }
                while (*p == ',') {
                    p++;
                    len = 0;
                    while (*p >= '0' && *p <= '9') {
                        len = (uint16_t)(len * 10u + (uint16_t)(*p - '0'));
                        p++;
                    }
                }
                if (len > 0u && len <= ESP_IPD_MAX) {
                    s_ipd_len  = 0u;
                    s_ipd_want = len;
                    s_line_len = 0u;
                    continue;
                }
            }
        }
        if (s_line_len < (ESP_LINE_MAX - 1u)) {
            s_line[s_line_len++] = (char)c;
        } else {
            s_line_len = 0u;        /* 超长行（上电乱码）直接丢掉 */
        }
    }
}

/* ------------------------------------------------------------ 初始化 */
int esp_init(void)
{
    memset(s_line, 0, sizeof(s_line));
    s_line_len  = 0u;
    s_ipd_len   = 0u;
    s_ipd_want  = 0u;
    s_ipd_ready = 0u;
    s_send_ok   = 0u;
    s_baud      = FM_ESP_BAUD;
    s_evt       = 0u;
    s_last_rx   = os_millis();
    s_last_tx_ok = os_millis();
    memset(&s_stat, 0, sizeof(s_stat));

    (void)fmt_strcpy(s_ssid, sizeof(s_ssid), FM_NET_SSID);
    (void)fmt_strcpy(s_pass, sizeof(s_pass), FM_NET_PASS);
    (void)fmt_strcpy(s_ip, sizeof(s_ip), FM_NET_SERVER_IP);
    s_port = FM_NET_SERVER_PORT;

    enter(ESP_ST_RESET);
    LOG_I("init, target %s:%u", s_ip, s_port);
    return APP_OK;
}

int esp_config(const char *ssid, const char *pass, const char *server_ip,
               uint16_t port)
{
    if (ssid) {
        (void)fmt_strcpy(s_ssid, sizeof(s_ssid), ssid);
    }
    if (pass) {
        (void)fmt_strcpy(s_pass, sizeof(s_pass), pass);
    }
    if (server_ip) {
        (void)fmt_strcpy(s_ip, sizeof(s_ip), server_ip);
    }
    if (port) {
        s_port = port;
    }
    LOG_I("config: ssid=%s ip=%s port=%u", s_ssid, s_ip, s_port);
    enter(ESP_ST_RESET);
    return APP_OK;
}

void esp_request_reconnect(void)
{
    send_at("AT+CIPCLOSE\r\n");
    enter(ESP_ST_BACKOFF);
    LOG_I("reconnect requested");
}

esp_state_t esp_state(void)
{
    return s_st;
}

int esp_is_online(void)
{
    return (s_st == ESP_ST_ONLINE) ? 1 : 0;
}

const char *esp_state_str(void)
{
    switch (s_st) {
    case ESP_ST_DOWN:    return "DOWN";
    case ESP_ST_RESET:   return "RESET";
    case ESP_ST_WAIT_AT: return "WAIT_AT";
    case ESP_ST_JOIN:    return "JOIN";
    case ESP_ST_TCP:     return "TCP";
    case ESP_ST_ONLINE:  return "ONLINE";
    case ESP_ST_BACKOFF: return "BACKOFF";
    default:             return "?";
    }
}

void esp_stat(esp_stat_t *out)
{
    if (out) {
        *out = s_stat;
    }
}

/* ------------------------------------------------------------ 发送 */
int esp_send(const uint8_t *p, uint16_t n)
{
    char   head[32];
    size_t len;

    if (p == NULL || n == 0u) {
        return APP_ERR_PARAM;
    }
    if (s_st != ESP_ST_ONLINE) {
        s_stat.drops++;
        return APP_ERR_IO;
    }
#if FM_USE_MOCK_ESP
    s_stat.tx_frames++;
    s_last_tx_ok = os_millis();
    return APP_OK;
#else
    len = fmt_snprintf(head, sizeof(head), "AT+CIPSEND=%u\r\n", n);
    s_send_ok = 0u;
    send_at(head);

    /* 等 '>' 提示符，短超时；拿不到就放弃这一帧，交给上层补传 */
    {
        uint32_t t = os_millis();
        uint8_t  c;
        int      got = 0;

        while ((os_millis() - t) < 800u) {
            if (hw_uart_read(HW_UART_WIFI, &c, 1u) == 1u) {
                if (c == '>') {
                    got = 1;
                    break;
                }
                /* 这段窗口里到达的下行命令 / CLOSED 事件不能扔，喂回行解析器 */
                feed_bytes(&c, 1u);
                os_delay_ms(1);     /* 有数据时也要让出 CPU：告警发送是在 JUDGE
                                     * 任务里同步做的，抢占太久会把喂狗的 MON
                                     * 任务饿死（实测 ALARM 后 IWDG 复位）。 */
            } else {
                os_delay_ms(2);
            }
        }
        if (!got) {
            s_stat.errors++;
            s_stat.drops++;
            /* 注意：这里原来是 LOG_W。它位于 判定/网络 任务 → net_send_alarm →
             * send_frame → esp_send 的调用链里，再叠上 log_printf 的 ~470B，
             * 会把 判 定 任务的栈打穿（这条路径只在在线+告警+提示符超时时才走）。
             * 降成 LOG_D，需要看时把 LOG_MIN_LEVEL 调到 DEBUG 即可。 */
            LOG_D("no '>' prompt");
            /* 等不到提示符说明链路/模块已经不在了（例如模块自己重启过）。
             * 切回 BACKOFF，让状态机重新走 AT→CWJAP→CIPSTART；
             * 否则会一直留在 ONLINE 里，每 30s 的 CIPSEND 全是 ERROR。 */
            enter(ESP_ST_BACKOFF);
            return APP_ERR_TIMEOUT;
        }
    }
    (void)hw_uart_write(HW_UART_WIFI, p, n);
    s_stat.tx_frames++;

    /* 等模块回 "SEND OK" 再返回：不等的话下一帧的 CIPSEND 会撞上模块正在
     * 发上一帧，被回 busy/ERROR，表现为 TXT 帧丢失、顺序乱。 */
    {
        uint32_t t = os_millis();
        uint8_t  c;
        while (!s_send_ok && (os_millis() - t) < 1200u) {
            if (hw_uart_read(HW_UART_WIFI, &c, 1u) == 1u) {
                feed_bytes(&c, 1u);
                os_delay_ms(1);     /* 同上：有数据时也轮一下，别把 MON 饿死 */
            } else {
                os_delay_ms(2);
            }
        }
        if (!s_send_ok) {
            s_stat.errors++;
            LOG_D("no SEND OK");
            return APP_ERR_TIMEOUT;
        }
    }
    s_last_tx_ok = os_millis();
    (void)len;
    return APP_OK;
#endif
}

uint16_t esp_recv(uint8_t *p, uint16_t max)
{
    uint16_t n;

    if (p == NULL || !s_ipd_ready) {
        return 0u;
    }
    n = (s_ipd_len < max) ? s_ipd_len : max;
    memcpy(p, s_ipd, n);
    s_ipd_ready = 0u;
    s_ipd_len   = 0u;
    s_stat.rx_frames++;
    return n;
}

/* ------------------------------------------------------------ 状态机 */
void esp_poll(void)
{
    uint8_t  buf[64];
    uint32_t got;
    uint32_t evt;
    /* 静态：esp_poll 在 net_poll 的调用链里，而 net_poll 栈上已有 rx[160]，
     * 再加 96 字节命令行 + LOG 的 500 多字节，NET 的 960B 栈放不下。
     * esp_poll 只在 NET 任务里被调用，不会有并发。 */
    static char cmd[96];

    if (s_st == ESP_ST_DOWN) {
        return;
    }

    while ((got = hw_uart_read(HW_UART_WIFI, buf, sizeof(buf))) > 0u) {
        feed_bytes(buf, (uint16_t)got);
    }
    evt = evt_take();

#if FM_USE_MOCK_ESP
    /* 桩：直接当作"永远在线"，用来在没有模块时跑通上报链路 */
    if (s_st != ESP_ST_ONLINE) {
        enter(ESP_ST_ONLINE);
        s_stat.reconnects++;
    }
    return;
#endif

    switch (s_st) {
    case ESP_ST_RESET:
        if (since() < 800u) {
            return;
        }
        hw_uart_flush_rx(HW_UART_WIFI);
        send_at("AT\r\n");
        enter(ESP_ST_WAIT_AT);
        break;

    case ESP_ST_WAIT_AT:
        if (evt & EV_OK) {
            /* 先关回显，再强制 station 模式：
             * 如果模块当时不是 station 模式（比如出厂/上次被设成 SoftAP），
             * AT+CWJAP 会立刻回 ERROR（日志里那种 ERROR 就是这个）。 */
            send_at("ATE0\r\n");
            send_at("AT+CWMODE=1\r\n");
            send_at("AT+CIPMUX=0\r\n");
            enter(ESP_ST_JOIN);
        } else if (since() > 2000u) {
            /* 两个波特率要轮着试。原来的逻辑是"115200 失败就切 9600，
             * 以后再也不回 115200 了"——只要第一次 AT 没赶上（模块刚上电
             * 还在启动、串口还没就绪），后面就永远停在 9600 等一个 115200
             * 的模块，现象就是日志里只剩 ESP silent。 */
            if (s_baud == 115200u) {
                s_baud = 9600u;
                (void)hw_uart_set_baud(HW_UART_WIFI, s_baud);
                LOG_W("no AT reply at 115200, retry at 9600");
                enter(ESP_ST_RESET);
            } else {
                s_baud = 115200u;
                (void)hw_uart_set_baud(HW_UART_WIFI, s_baud);
                LOG_E("ESP silent: check 3V3 current, CH_PD=high, TX/RX swapped");
                enter(ESP_ST_BACKOFF);
            }
        }
        break;

    case ESP_ST_JOIN:
        if (s_tries == 0u) {
            /* 先丢掉上一条命令(ATE0 / AT+CIPMUX)迟到的回显事件：
             * 它们如果带回 ERROR/FAIL，会在下面被误判成 join 失败。 */
            s_evt = 0u;
            evt   = 0u;
            (void)fmt_snprintf(cmd, sizeof(cmd), "AT+CWJAP=\"%s\",\"%s\"\r\n",
                               s_ssid, s_pass);
            send_at(cmd);
            s_tries = 1u;
        }
        if (evt & EV_GOT_IP) {
            s_st = ESP_ST_TCP;
            s_t0 = os_millis();
            s_tries = 0u;
        } else if ((evt & EV_FAIL) || since() > 15000u) {
            LOG_W("join '%s' failed", s_ssid);
            enter(ESP_ST_BACKOFF);
        }
        break;

    case ESP_ST_TCP:
        if (s_tries == 0u) {
            s_evt = 0u;
            evt   = 0u;
            (void)fmt_snprintf(cmd, sizeof(cmd),
                               "AT+CIPSTART=\"TCP\",\"%s\",%u\r\n",
                               s_ip, s_port);
            send_at(cmd);
            s_tries = 1u;
        }
        if (evt & EV_CONNECT) {
            enter(ESP_ST_ONLINE);
            s_stat.reconnects++;
            LOG_I("online -> %s:%u", s_ip, s_port);
        } else if ((evt & EV_FAIL) || since() > 8000u) {
            enter(ESP_ST_BACKOFF);
        }
        break;

    case ESP_ST_ONLINE:
        if (evt & EV_CLOSED) {
            LOG_W("link closed by peer");
            enter(ESP_ST_BACKOFF);
        } else if (evt & EV_READY) {
            /* 收到 "ready"：模块自己重启过（wdt 复位/掉电）。它不会发 CLOSED，
             * 必须自己重新走一遍 AT → CWJAP → CIPSTART，否则会一直卡在 ONLINE。 */
            LOG_W("ESP rebooted (ready), reconnect");
            enter(ESP_ST_RESET);
        } else {
            /* 静默死链：对端关机/拔网线不发 FIN，靠"90 秒无收也无发"判定 */
            uint32_t now = os_millis();
            uint32_t rx_idle = now - s_last_rx;
            uint32_t tx_idle = now - s_last_tx_ok;
            if (rx_idle > 90000u && tx_idle > 90000u) {
                LOG_W("link silent for %lu s, force reconnect",
                      (unsigned long)(rx_idle / 1000u));
                send_at("AT+CIPCLOSE\r\n");
                enter(ESP_ST_BACKOFF);
            }
        }
        break;

    case ESP_ST_BACKOFF: {
        uint32_t shift = (s_tries < FM_NET_RETRY_MAX) ? s_tries : FM_NET_RETRY_MAX;
        uint32_t wait  = 2000u << shift;
        if (since() > wait) {
            s_tries++;
            LOG_I("reconnect try %u after %lu ms", s_tries, (unsigned long)wait);
            send_at("AT+CIPMUX=0\r\n");
            enter(ESP_ST_RESET);
        }
        break;
    }

    default:
        enter(ESP_ST_RESET);
        break;
    }
}
