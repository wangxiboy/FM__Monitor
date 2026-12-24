# 演示脚本（从 0 开始）—— 题目 C「城市小功率 FM 黑电台智能监测系统」

> 全程约 10~12 分钟：上电自检 → 从零建白名单 → 监测展示 → 告警 → 掉电保持 → 恢复 → 听台。
> 括号里的（可选）可跳过；带 ⚠ 的会改 Flash 里的白名单，确认好再做。
> 串口终端：115200 8N1，**勾“发送新行”**；上位机 `ui.py` 全程开着。

## 0. 开始之前（不操作，逐项确认）

| 项 | 应该有 | 怎么确认 |
|---|---|---|
| 接线 | TEA5767：VCC 5V、GND、SCL→PB6、SDA→PB7、ANT 接导线；OLED：VCC 3.3V、GND、SCL→PB8、SDA→PB9；ESP-01S 已配好（SSID FMMon）| 看接线图 `Docs/wiring.png` |
| 固件 | 最新版（含 TUNE、门限默认 4）| 开机日志第一行 `build: ...` |
| 手机热点 | 2.4G，SSID `FMMon`，密码 `i9t46ack9y6f` | 手机热点页 |
| PC 连热点 | IPv4 = `10.116.198.111` | `ipconfig` |
| 上位机 | `cd HOST\pc_monitor` → `python ui.py`（可加 `--topmost`）| 窗口出来；`netstat -ano \| findstr :8080` 有 LISTENING |
| 串口终端 | 115200 8N1，勾“发送新行” | 敲 `STATUS` 有回包 |

## 1. 上电 → 自检（约 10 秒，全自动）

按 RESET/上电，串口应出现：

```
FM black-station monitor  v1.0.0  hw=F103C8+5767
sysclk = 72000000 Hz
---- self test ----
TEA5767 @0x60 : OK
db: 5 entries, page=A seq=.. flags=0x0001
whitelist: 5 entries, page A(...,ok=1) B(...,ok=1)
boot mode = MONITOR
TEA   init ok (pll=12003)
net cfg from flash: ssid=FMMon -> 10.116.198.111:8080
tasks created, heap free = 816 bytes
starting scheduler ...
online -> 10.116.198.111:8080
TIME  time synced, unix=...
```

**讲**：FM 收音芯片在线；**白名单 5 条 + 模式 MONITOR 从 Flash 读回（掉电不丢）**；网络配置保存在 Flash；10 秒内自动连热点、自动对时（北京时间）。

## 2. 从零建白名单（约 4 分钟）—— 相当于“首次使用/学习合法频道”

（如果只是看演示、不想重建，可跳到第 3 步；白名单现在是好的。）

**2.1 清空 + 进入建库期**
```
WLCLEAR          （⚠ 清空并写 Flash；也可以点上位机「清空白名单」）
BUILD
```
预期：
```
whitelist cleared by host
build session reset
BUILD mode: alarms off, statistics cleared
db saved ... flags=0x0000
```

**2.2 等 ≥6 轮**（默认周期 30 s，一轮 4.5 s → 每轮约 34.5 s，6 轮约 3.5 分钟）
- 期间不用操作；OLED 第 2/3 页 `#N` 每轮 +1；串口每 30 s 的 `hb` 里 `scan=` 在涨；
- 想快：串口连敲 `SCAN`（每次一轮 4.5 s，间隔 ≥6 秒），敲 6 次；
- 进度看 `STATUS` → `judge : threshold 4, build rounds N, candidates M`。

**2.3 看候选表**
```
CAND
```
预期（典型）：
```
-- candidates: 5 (from 7 rounds, min_hits=60%)
idx  freq    hits  lv[min..max]  day night
 0    87.7     6   10..13  ...
 ...
```
**讲**：hits=命中轮数；lv=该台场强范围（以后写进白名单做基准）；独立峰判据把强台裙边排除在外。

**2.4 提交 → 自动回到 MONITOR**
```
COMMIT 60
```
预期：
```
commit: 5 stations from 7 rounds (min_hits=60)
committed 5 station(s), now MONITOR mode
db saved ... cnt=5 flags=0x0001
```
**2.5 验收**
```
WL
STATUS
```
预期：5 行白名单；`mode : MONITOR, wl 5 entries`、`scan : period 30 s, ...`、`judge : threshold 4`。

## 3. 监测展示（约 2 分钟）

**3.1 OLED（**KEY1 短按**翻页，不再自动轮播；出现新告警会自动跳到 3/3 告警页一次）**

| 页 | 内容 |
|---|---|
| 1/3 状态 | 时间、`floor:5 pts:206`、`scan xx.x MHz`、`cost:4531 ms`、`net:ONLINE`、`log:4/378`、`up:..s wl:5` |
| 2/3 频谱 | `SPECTRUM 2/3 #N` + 206 根柱 + 扫描竖线（黑线从左往右扫）|
| 3/3 告警 | `LAST ALARM` + freq/rssi/score/reason/seq（没告警时 none）|

**3.2 上位机**
- 右栏节点状态：`节点 : 1`、`最后收包`、`帧数(SPEC/EVT/HB/TXT)`、`CRC 错 : 0`、`噪声底 : 5`、`告警数`、`最近频谱: HH:MM:SS（共 N 行历史）`，以及解析出的 `模式 / 扫描 / 判定 / 本地日志 / 网络`；
- 瀑布图：横轴 87.5~108 MHz，**每 30 秒多一行**，5 条亮带=5 个台；鼠标悬停读 `93.4 MHz 电平 14 级`；顶部有颜色图例；
- 最新频谱曲线：带坐标轴，黄点标出高于噪声底+4 的峰（87.7/93.4/95.1/95.6/96.3）；
- 点 `看状态 STATUS` → 节点回传 10 行；点 `看白名单` → 5 行；点 `立即扫描` → 约 5 秒后瀑布图多一行、`SPEC` +1。

**3.3 串口导出频谱（报告素材）**
```
DUMP
```
→ 打印 `ts=... floor=5 valid=1` + `freq_mhz,level` 206 行 → 复制进 Excel 画折线图。

## 4. 可疑信号演示：判定 → 告警 → 上报（约 2 分钟）

（等价模拟：把一个台从白名单删掉 = 出现一个“不在白名单的频点”）

```
WL DEL 963            （RAM 改动，不 WSAVE）
```
看到 `deleted 963 (wl=4), remember: WSAVE`。

等 **3 轮**（30 s/轮 ≈ 1.5~2 分钟；或点 `立即扫描` 3 次、每次间隔 ≥6 秒）
（**想一轮就出告警**：先敲 `HITS 1` 把“连中 3 轮”改 1 轮，下一轮扫完立刻 ALARM，约 5 秒；演示完 `HITS 3` 改回）。第 3 轮后串口：

```
I/ALARM ALARM 96.4 MHz  level=13  score=4  reason=0x01  hit=3
I/APP   alarm handled: ring=1 record(s)
```

同时：
- 上位机 **告警列表** 新增一行：`HH:MM:SS  96.4MHz  lv12  score 4  不在白名单  seq=1`；
- `EVT` +1、`告警数 : 1`；
- 板子 **PB5 告警灯亮**；
- OLED 自动跳到 3/3 告警页。

再敲：
```
LOG 5
```
→ `log: 1 records` + `[0] ... 96.4 MHz lv=13 score=4 rsn=0x01 st=2 seq=1`（`st=2`=ALARM）。

## 5. 本地数据库 + 掉电保持（约 30 秒）

1. 按 RESET；
2. 开机日志：`I/LOGR init: N records in 6 page(s)`（N≥1 → 告警记录掉电不丢）；
3. `LOG 10` → 记录仍在；
4. 上位机自动重连回 `节点 : 1`；
5. `看白名单` → 5 条（Flash 里的）。

## 6. 恢复现场（约 2.5 分钟）

```
WLOAD
THR 4
```
- `WLOAD` → `reloaded, wl=5`（96.3 回到白名单）；
- 等 5 轮 → 串口 `I/ALARM 96.4 MHz closed (signal gone)`；告警列表收尾，告警数回 0。

## 7.（可选）已知频道异常演示

（把 93.4 的场强上限改小，让真台变成“场强突变”）

```
THR 2
WL ADD 934 4 2
```
→ 3 轮后 `I/ALARM ALARM 93.4 MHz ... reason=0x08 hit=3`（场强突变）；
恢复：
```
WLOAD
THR 4
```

## 8.（可选）听台演示：让评委直接听到电台

需要把 TEA5767 模块的 LOUT/ROUT 接耳机（可串 10µF 电容）：

```
TUNE 934
```
- 串口 `I/APP LISTEN 93.4 MHz (TUNE 0 or SCAN to exit)`；
- OLED 第 1/3 页的 `scan` 那行变成 `LISTEN 93.4 MHz`；
- 耳机里就是 93.4 MHz 的节目 ↔ 频谱/瀑布图上 93.4 那根高柱；
- `TUNE 877` / `TUNE 951` / `TUNE 956` / `TUNE 963` 依次换台；
- `TUNE 0`（或 `SCAN`、点 `立即扫描`）退出，恢复自动扫描。

## 9.（可选，需发射器）真信号注入

车载 MP3 发射器设 98.7 MHz，放屏蔽盒里靠近天线（默认门限 4 已够）：
→ 3 轮后 `ALARM 98.7 MHz ... reason=0x01 hit=3` → 关发射器 5 轮后 closed。

## 10. 收尾数字

| 项 | 数值 |
|---|---|
| 全频段扫描 | 87.5~108.0 MHz / 0.1 MHz 步进 / 206 点 / 一轮约 4.5 s |
| 扫描周期 | 默认 30 s（`PERIOD` 可调 10~3600 s）|
| 场强分辨率 | 4 位 0~15 级（TEA5767）|
| 白名单 | 5 个台：87.7 / 93.4 / 95.1 / 95.6 / 96.3 MHz，lv 10~15 |
| 判定 | 不在白名单 +4 +偏频 +2 +夜间 +1 +突变 +2 +多轮 +2；**默认门限 4**；连 3 轮命中 ALARM、连 5 轮未命中 CLOSED |
| 资源 | Flash ~45.4 KB（79%）；RAM ~20.4 KB（99.8%）；FreeRTOS 堆 9.5 KB |
| 代码 | 固件 ~7.7k 行 + 上位机 ~0.9k 行；git 40+ commits |
| 未做/限制 | 24 h 长跑尚未跑完；SD/音频取证未启用；无多点协同；按键/OLED 是附加 |

## 11. 应急恢复（演砸了用）

| 情况 | 命令/操作 |
|---|---|
| 白名单/模式被改乱 | `WLOAD`（读回 Flash）|
| 门限改乱 | `THR 4`（默认）|
| 周期改乱 | `PERIOD 30` |
| 串口无反应 | 确认 115200、勾“发送新行”、重开串口工具 |
| 上位机没数据 | 重启 ui.py；`netstat` 8080；确认热点 FMMon 还开着 |
| 模式是 BUILD | 等 ≥6 轮后 `COMMIT 60`；或重建库（见第 2 节）|
