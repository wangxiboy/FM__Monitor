# 演示脚本 —— 题目 C「城市小功率 FM 黑电台智能监测系统」

> 全过程约 6~8 分钟。分「必演」和「可选」；带 ⚠ 的命令/按钮会影响 Flash 里的白名单，演示时谨慎。
> 上位机命令（`ui.py` 已在运行、节点在线）与串口命令都能做同一件事，本脚本以串口为准。

## 0. 开机前检查（不做操作）

| 项 | 状态 | 确认方法 |
|---|---|---|
| 手机热点（2.4G）| 开着，SSID `FMMon` | 手机看热点页 |
| PC 连热点 | IPv4 应为 `10.116.198.111` 或热点网段 | `ipconfig` |
| `ui.py` | 只开一个窗口 | `netstat -ano \| findstr :8080` 看 LISTENING |
| 串口终端 | 115200 8N1，勾“发送新行” | 敲 `STATUS` 有回包 |
| 天线 | TEA5767 ANT 接一段导线 | 目视 |

> 若 `ui.py` 节点数不是 1 或 CRC 错不是 0：关掉 ui.py 重开（server 90 s 超时会自动清掉旧连接）。

## 1. 上电自检（约 10 秒，自动化）

按 RESET 或上电，串口应依次出现：

```
I/MAIN  FM black-station monitor  v1.0.0  hw=F103C8+5767
I/MAIN  sysclk = 72000000 Hz
I/APP   ---- self test ----
I/APP   TEA5767 @0x60 : OK
I/APP   OLED    @0x3C : probing on soft I2C
I/DB    net config loaded: ssid=FMMon ip=10.116.198.111 port=8080
I/DB    db: 5 entries, page=A seq=.. flags=0x0001
I/APP   whitelist: 5 entries, page A(..,ok=1) B(..,ok=1)
I/APP   boot mode = MONITOR
I/TEA   init ok (pll=12003)
I/ESP   config: ssid=FMMon ip=10.116.198.111 port=8080
I/APP   tasks created, heap free = 816 bytes
I/MAIN  starting scheduler ...
...
I/ESP   online -> 10.116.198.111:8080
I/TIME  time synced, unix=...
```

**要讲的点**：一条条核对 → FM 收音模块在、白名单 5 条从 Flash 读回（flags=0x0001=监测模式）、网络配置掉电保留、ESP 约 10 秒内自动联网并自动对时（北京时间）。

## 2. OLED 第 0 步：不用按键，自动翻页（约 20 秒）

每 6 秒自动换页，三页循环：

| 页 | 内容 | 说什么 |
|---|---|---|
| 1/3 状态页 | `T:` 北京时间、`floor:` 噪声底、`scan:` 当前扫描进度、`cost:` 上一轮耗时、`net:ONLINE`、`log:4/378`、`up:..s wl:5` | 设备状态 |
| 2/3 频谱页 | `SPECTRUM 2/3 #N` + 206 根柱子 + 扫描竖线（黑线从左往右扫） | 全频段 87.5~108 MHz，5 个高柱=5 个台；`#N` 每轮 +1 |
| 3/3 告警页 | `LAST ALARM 3/3` + freq/rssi/score/reason/seq | 最近一次告警（应显示上一轮演示的 96.4 MHz；重启后为 none）|

> 没有按键也会自动翻页；若接了 KEY1 短按可手动翻页。

## 3. 上位机 `ui.py`（约 1 分钟）

1. 指右栏 **节点状态**：
   - `节点 : 1`、`最后收包 : 0.x s 前`、`CRC 错 : 0`、`噪声底 : 5`
   - `帧数 : ... (SPEC x / HB y)` 持续增长
   - 下面还有解析出的 `模式 : MONITOR, wl 5 entries`、`扫描 : period 30 s, last 4531 ms`、`判定 : threshold 6` …
2. 指 **瀑布图**：横轴 87.5~108 MHz，每 30 秒多一行；5 条竖直亮线就是 5 个台；悬停鼠标能读 `xx.x MHz 电平 N 级`。
3. 点 **`看状态 STATUS`** → 下方“节点回传”出现 10 行状态文本。
4. 点 **`看白名单`** → 5 行合法频道（频率/场强范围/时段）。
5. 点 **`立即扫描`** → 等约 5 秒 → 瀑布图马上多一行、右上 `SPEC` 计数 +1。

## 4. 功能 2 演示：判定 → 告警 → 上报（约 2 分钟）

（不用发射器，用“从白名单删一个台 = 出现一个不在白名单的频点”等价演示）

串口依次敲：

```
THR 3
WL DEL 963
```

看到：

```
I/CON   threshold -> 3
I/APP   threshold -> 3
I/CON   deleted 963 (wl=4), remember: WSAVE
```

**不要敲 WSAVE**。然后等 3 轮（默认 30 s 一轮，约 1.5~2 分钟；嫌慢可连点上位机「立即扫描」 3 次，间隔 ≥6 秒）。第 3 轮后串口出现：

```
I/ALARM ALARM 96.4 MHz  level=.. score=3 reason=0x01 hit=3
I/APP   alarm handled: ring=1 record(s)
```

同时：
- 上位机 **告警列表** 新增一行：`HH:MM:SS  96.4MHz  lv12  score 3  不在白名单  seq=1`
- 帧数 `EVT` +1、`告警数 : 1`
- 板子 **PB5 告警灯亮**
- OLED 自动跳到 3/3 告警页

再串口敲：

```
LOG 5
```

应输出 `log: 1 records` + `[0] ... 96.4 MHz lv=.. score=3 rsn=0x01 st=2 seq=1`（`st=2` = ALARM）。

## 5. 本地数据库 + 掉电保持（约 30 秒）

1. 按 RESET；
2. 开机日志出现：`I/LOGR init: N records in 6 page(s)`（N≥1，说明告警记录掉电不丢）
3. `LOG 10` → 记录仍在；
4. 上位机自动重连回 `节点 : 1`；
5. `看白名单` 仍 5 条（Flash 里的白名单）。

## 6. 恢复现场（约 2.5 分钟）

```
WLOAD
THR 6
```

- `WLOAD` → `reloaded, wl=5`（96.3 回到白名单）
- 等 5 轮（或点「立即扫描」），串口出现 `I/ALARM 96.4 MHz closed (signal gone)`，告警列表收尾（CLOSED），告警数回 0。

## 7.（可选，需车载 MP3 发射器）真信号注入

- 串口 `THR 3`；
- 车载 MP3 发射器设 98.7 MHz、放音乐，屏蔽盒内靠近 TEA5767 天线；
- 3 轮后 `I/ALARM ALARM 98.7 MHz ... hit=3` → 上位机告警列表出现 98.7 MHz；
- 关掉发射器，5 轮后 closed；
- 恢复 `THR 6`。

## 8. 收尾：报关键数字

| 项 | 数值 |
|---|---|
| 全频段扫描 | 87.5~108.0 MHz，0.1 MHz 步进，206 点，一轮约 4.5 s |
| 扫描周期 | 默认 30 s（`PERIOD` 可调 10~3600 s） |
| 场强分辨率 | 4 位 0~15 级（TEA5767） |
| 白名单 | 5 个台：87.7 / 93.4 / 95.1 / 95.6 / 96.3 MHz，lv 10~15 |
| 告警 | 判据：不在白名单 +3、偏频 +2、夜间 +1、突变 +2、多轮 +2；连 3 轮命中升级 ALARM，连 5 轮未命中 CLOSED |
| 资源 | Flash ~44 KB / 56 KB；RAM ~20.4 KB / 20 KB 上限（FreeRTOS 堆 9.5 KB）|
| 代码 | 固件 ~7.7k 行 + 上位机 ~0.7k 行；git 30+ commits |
| 未做/限制（如实说） | 24 h 长跑尚未跑完；SD/音频取证未启用；无多点协同；按键/OLED 是附加 |

## 9. 应急恢复命令（演砸了用）

| 情况 | 命令 |
|---|---|
| 白名单被误删/改乱 | `WLOAD`（读回 Flash） |
| 门限改乱 | `THR 6` |
| 周期改乱 | `PERIOD 30` |
| 模式不对 | 点 `① 进入建库期` 重新建库，或重启（模式位在 Flash） |
| 串口无反应 | 确认 115200/发送新行；重启串口工具 |
| 上位机无数据 | 重启 ui.py；确认 `netstat` 8080；确认手机热点 FMMon 仍开 |

## 10.（可选）“听台”演示：让评委直接听到电台

需要先把 **TEA5767 模块的 LOUT / ROUT（或 L/R）音频输出接到耳机**（模块上一般有这两个脚，串 10µF 电容更稳）。

串口：

```
TUNE 934
```

- 串口应出现 `I/APP LISTEN 93.4 MHz (TUNE 0 or SCAN to exit)`
- OLED 第 1/3 页的扫描进度那行变成 `LISTEN 93.4 MHz`
- 此时耳机里就是 93.4 MHz 的节目——和频谱/瀑布图上 93.4 那根高柱对得上
- 自动扫描暂停；敲 `TUNE 0`（或 `SCAN`、点“立即扫描”）退出，恢复自动扫描

> 可依次 `TUNE 877` / `TUNE 934` / `TUNE 951` / `TUNE 956` / `TUNE 963`，就是白名单里的 5 个台。
