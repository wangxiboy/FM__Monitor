# FM_Monitor —— 城市小功率 FM 黑电台智能监测节点

> 嵌入式课程设计 · 选题 C
> 主控 STM32F103C8T6 ｜ 接收 TEA5767 ｜ 联网 ESP-01S（ESP8266）｜ RTOS FreeRTOS 10.5.1

本文档是**给接手这个工程的组员看的**。看完你应该能：把工程编出来、烧进去、在串口上看到第一轮频谱，
并且在**不改动别人文件**的前提下加自己的功能。


## 0.0 团队分工

| 姓名 | 角色 | 负责内容 |
|---|---|---|
| **组员 A**（组长） | 组长 · 主控与调度 / 扫描 / 判定 / 告警 / 建库 模块 / 主讲 | 四层架构与 FreeRTOS 五任务划分；`app_tasks.c`、`app_console.c`、`app_report.c`；`mid_scan.c`、`mid_judge.c`、`mid_alarm.c`、`mid_wl_build.c`、`mid_station_db.c`、`mid_log_ring.c`、`mid_time.c`；`app_config.h`、`common.h`；联调定位（看门狗/栈/I²C 并发/判定参数）；GitHub 维护、演示脚本、答辩主讲 |
| **组员 B** | 硬件与底层驱动 | 硬件选型与接线（STM32F103C8T6 / TEA5767 / OLED / ESP-01S / 按键 / LED / 电源 / 天线）；接线图 `Docs/wiring.png`；`hw_port_stm32f1.c`、`bsp_tea5767.c`、`bsp_oled.c`（+ `oled_font.c`）、`bsp_key.c`、`bsp_audio.c`、`bsp_flash.c`；硬件调试（OLED 软 I²C 时序 / 上电延时 / NACK 恢复、I²C 接触、天线） |
| **组员 C** | 通信与上位机 | `bsp_esp8266.c`（AT 状态机 / +IPD 解析 / 退避重连）；`mid_proto.c`、`mid_net_at.c`（TCP 帧格式、上报节拍、断网缓存）；`HOST/pc_monitor/*.py`（`server.py`、`ui.py`、`proto.py`：瀑布图 / 频谱曲线 / 告警列表 / 节点状态 / 控制按钮）；上下位机联调、网络配置（热点 / IP / 防火墙） |

> 共同：每人一份大作业报告（9 章模板，各自章节详写）；阶段汇报与最终汇报 PPT 共同审阅；演示排练与现场答辩。

---

## 0. 现在这个工程到了什么程度

| 项目 | 状态 |
|---|---|
| 编译 | ✅ GCC 7.3.1 (arm-none-eabi) 零 error 零 warning；Keil 工程已生成 |
| Flash 占用 | 43384 B / 56 KB（75.7%），其中 .text 36.2KB / .rodata 6.8KB |
| RAM 占用 | 20040 B / 20 KB（97.9%）：.data+.bss 17.1KB + 主栈 2KB + newlib 堆 0.5KB（FreeRTOS 堆 9.5KB，任务栈都从这里出） |
| 分层检查 | ✅ python Docs/check_layers.py 全项通过（无越层、无 malloc、栈预算够） |
| 已实现 | 全频段扫描、噪声底、六级判定、告警状态机、白名单 Flash A/B 双页、环形日志、ESP8266 AT 状态机 + 上报、OLED、按键、串口命令行、FreeRTOS 五任务 |
| 看门狗 | ✅ 独立看门狗已启用（2s 超时，MonTask 每秒喂），可用 `FM_ENABLE_WDG 0` 关掉调试 |
| 未实现（预留接口） | SD 卡 + FatFs 音频取证（`FM_ENABLE_SD/AUDIO` 已留开关与桩）、多点协同、IF 频偏判据的阈值标定（`FM_USE_IF_FINGERPRINT` 默认 0） |

> 结论：**主链路（扫描 → 判定 → 上报）已经完整**，插上板子就能跑。
> SD 卡/音频取证本项目**不使用**（`FM_ENABLE_SD=0`、`FM_ENABLE_AUDIO=0`），
> 驱动与扇区读写代码保留在 `BSP/bsp_sdcard.c` 里，但完全不参与运行。



# 代码清单

| 层       | 文件                                                         | 作用                                                         |
| -------- | ------------------------------------------------------------ | ------------------------------------------------------------ |
| **HOST** | `server.py` / `ui.py` / `proto.py`                           | TCP 服务端、瀑布图界面、帧编解码                             |
| **APP**  | `main.c` `app_tasks.c` `app_console.c` `app_report.c` `log.c` `fmt.c` `stm32f10x_it.c` + `oled_font.c` | 五任务、命令分发、串口命令行、文本报告、日志、snprintf、异常转储 |
| **MID**  | `mid_scan` `mid_judge` `mid_alarm` `mid_station_db` `mid_log_ring` `mid_wl_build` `mid_time` `mid_proto` `mid_net_at`（9 个模块 18 文件） | 扫描/判定/告警/白名单/日志/建库/时间/协议/网络节拍，**纯 C 不碰硬件** |
| **BSP**  | `bsp_tea5767` `bsp_esp8266` `bsp_oled` `bsp_flash` `bsp_key` `bsp_audio` `bsp_sdcard`（7 个 14 文件） | 各芯片驱动，只调 `hw_port_*`                                 |
| **PORT** | `hw_port_stm32f1.c` `os_port_freertos.c` `syscalls.c`        | 唯一碰寄存器、唯一 include FreeRTOS                          |
| **工程** | `Makefile` `build.ps1` `STM32F103C8Tx_FLASH.ld` `MDK-ARM/*` `Docs/check_layers.py` | 双构建链 + 分层检查器                                        |



---

## 1. 五分钟编译 + 烧录

### 路线 A：GCC（推荐，已验证）

需要两样东西：
- `arm-none-eabi-gcc`（GNU Arm Embedded Toolchain，装完记得勾选加入 PATH）
- `make`（装 Git for Windows 后，把 `C:\Program Files\Git\usr\bin` 加进 PATH）

```powershell
cd FM_Monitor
.\build.ps1                 # 编译，产物在 Build\
.\build.ps1 -Clean          # 彻底重编
```

产物：
- `Build\FM_Monitor.hex` —— 烧录用这个
- `Build\FM_Monitor.bin` —— 也可以用这个
- `Build\FM_Monitor.map` —— 查内存占用、查函数地址

烧录：**STM32CubeProgrammer** 或 **ST-Link Utility** → 选 hex → Download。
（ST-Link 接线：SWDIO→PA13、SWCLK→PA14、GND、3.3V）

### 路线 B：Keil MDK5

双击 `MDK-ARM\FM_Monitor.uvprojx`，直接 F7 编译。

工程里已经配好了：器件 `STM32F103C8`、8 个文件分组、头文件路径、宏定义
（`USE_STDPERIPH_DRIVER,STM32F10X_MD,HSE_VALUE=8000000`）、分散加载文件 `FM_Monitor.sct`。

**如果 Keil 打不开这个工程**（不同版本对 uvprojx 的兼容性偶尔出问题），按下面 6 步手动新建一次，不会超过 5 分钟：

1. Project → New µVision Project → 选 `STM32F103C8`
2. 在 RTE 里**不勾**任何组件（不使用 CMSIS-RTOS，直接用裸 FreeRTOS 源码）
3. 按下面这张表建 8 个 Group 并 Add Existing Files：

| Group | 目录 | 说明 |
|---|---|---|
| Core | `Core/Src/*.c` | main / app_tasks / app_console / log / fmt / stm32f10x_it |
| Port | `Port/*.c` | hw_port_stm32f1 / os_port_freertos / syscalls |
| BSP | `BSP/*.c` + `Core/Src/oled_font.c` | 各外设驱动 |
| MID | `MID/*.c` | 业务逻辑 |
| Startup | `ThirdParty/CMSIS/startup_arm/startup_stm32f10x_md.s` | **Keil 用这一份（armasm 语法）** |
| CMSIS | `ThirdParty/CMSIS/system_stm32f10x.c` | |
| StdPeriph | `ThirdParty/StdPeriph/src/*.c` | 11 个文件 |
| FreeRTOS | `ThirdParty/FreeRTOS/*.c` + `portable/ARM_CM3/port.c` + `portable/MemMang/heap_4.c` | |

4. Options for Target → C/C++ → Include Paths 加上：
   `..\Core\Inc;..\Port;..\BSP;..\MID;..\ThirdParty\CMSIS;..\ThirdParty\StdPeriph\inc;..\ThirdParty\FreeRTOS\include;..\ThirdParty\FreeRTOS\portable\ARM_CM3`
5. C/C++ → Define 填 `USE_STDPERIPH_DRIVER,STM32F10X_MD,HSE_VALUE=8000000`，勾 C99
6. Debug → 选 ST-Link；Utilities → Settings → 勾 Reset and Run

> ⚠️ 用 Keil 时**不要**打开 MicroLIB，也不要勾 "Use Memory Layout from Target Dialog"，
> 分散加载文件用 `MDK-ARM\FM_Monitor.sct`（它把最后 8KB 留给了数据区）。

---

## 2. 接线

| 模块 | 引脚 | 说明 |
|---|---|---|
| TEA5767 | PB6(SCL) / PB7(SDA) | 硬件 I²C1，7 位地址 0x60，模块自带 4.7k 上拉 |
| OLED | PB8(SCL) / PB9(SDA) | **软件** I²C，地址 0x3C。刻意不复用 I²C1，见下方说明 |
| ESP-01S | PA2→ESP RX / PA3←ESP TX | USART2，115200（老固件 9600 会自动重试） |
| ESP-01S 使能/复位 | CH_PD/EN → 3V3、RST → 3V3 | 直接接 3.3V_B 即可；PB12/PB13 保留为可选控制（代码上电即拉高，悬空无影响） |
| MicroSD | — | **本项目不使用**（`FM_ENABLE_SD=0`） |
| 音频（可选） | PA1 | ADC1_IN1，8kHz |
| 按键 | PB0 / PB1 | 内部上拉，按下为低 |
| 指示灯 | PC13（心跳）/ PB5（告警） | PC13 低电平点亮 |
| 调试串口 | PA9 / PA10 | USART1，115200 8N1，接 USB-TTL |



TEA5767  SCL/SDA → PB6/PB7      OLED  SCL/SDA → PB8/PB9
ESP-01S  TX → PA3  RX → PA2     CH_PD → 3V3_B
         RST → 3V3_B            GPIO0 → 10k 上拉（高=运行）
调试口   TTL-TX → PA10   TTL-RX → PA9（必须共地）
按键     PB0/PB1 → GND        灯  PC13 / PB5 → 330Ω



### 三个必须注意的硬件点

1. **ESP-01S 必须单独供电。** 8 针模块峰值 300mA，最小系统板上的 AMS1117 带不动，会周期性重启
   （表现：日志里反复 `ESP silent`）。给它一路独立 3.3V LDO + 470µF 电解 + 100nF。
   `CH_PD` 必须拉高（直接接 3.3V_B 即可；也可以接 PB13，代码上电会拉高）；`GPIO0` 悬空或拉高才是运行模式（拉低进下载模式）。
2. **天线。** FM 波长约 3m，理想是 1/4 波长 ≈ 75cm。用 10cm 短线"收不到台"不是芯片坏了。
   天线竖直、架高、远离电源适配器。
3. **OLED 为什么不和 TEA5767 共用 I²C1。** 刷一屏要搬 1KB 显存，占住总线 8~10ms，
   正好把 FM 的调谐时序拖乱。分开走物理隔离，代价只是两个 GPIO。

---

## 3. 分层：改代码之前先认清自己在哪一层

```
HOST   pc_monitor/*.py                 ← 只依赖"帧格式"这一个契约
  ▲ │
APP    Core/Src/{main,app_tasks,app_console}.c   ← 只做调度，不放算法
  ▼
MID    MID/mid_*.c                     ← 纯 C，不 include 任何 HAL/StdPeriph 头文件
  ▼
BSP    BSP/bsp_*.c                     ← 只调 hw_port_*，不碰寄存器
  ▼
PORT   Port/hw_port_stm32f1.c          ← 唯一碰 STM32 外设的文件
       Port/os_port_freertos.c         ← 唯一 include FreeRTOS 的文件
  ▼
HW     ThirdParty/{CMSIS,StdPeriph,FreeRTOS}
```

**三条纪律（评审时逐条查）：**

| 纪律 | 违反的后果 |
|---|---|
| `MID` 不许 `#include "stm32f10x.h"` 或 `hw_port.h` | 判定算法就没法在 PC 上跑，调门限只能烧板子 |
| `BSP` 不许做业务判断（不许出现"大于 10 就报警"） | 阈值一调整就得改驱动，A 和 B 会互相踩 |
| `APP` 不许写算法、不许直接调 `hw_*` | 任务层变胖后，时序问题无法定位 |

**判断一个文件该放哪层，只问一句话：它碰不碰寄存器、知不知道硬件长什么样。**

`MID` 允许用 `os_port.h` 里的同步原语和 `os_delay_ms`，但**不许创建任务**。

---

## 4. 找文件：谁负责什么

| 文件 | 里面写什么 | 谁负责（A=组长 / 固件  B=硬件 / 驱动  C=通信 / 上位机） |
|---|---|---|
| `Core/Inc/app_config.h` | **全部可调参数**（频段、驻留、周期、阈值、容量、引脚、栈大小）。改参数只改这里 | **组员 A**（组长） |
| `Core/Inc/common.h` | 跨模块的数据结构：`spectrum_t`、`wl_entry_t`、`alarm_t`、`cmd_t`、事件位 | A |
| `Port/hw_port_stm32f1.c` | 时钟、GPIO、USART、I2C、SPI、ADC+DMA、Flash、看门狗、DWT 延时 | B |
| `Port/os_port_freertos.c` | FreeRTOS 封装：任务、队列、互斥量、事件组 | A |
| `BSP/bsp_tea5767.c` | 调谐、读电平/IF/立体声、总线死锁恢复 | B |
| `BSP/bsp_esp8266.c` | AT 指令状态机、`+IPD` 定长解析、断线退避 | C |
| `BSP/bsp_oled.c` + `Core/Src/oled_font.c` | SSD1306 驱动 + 6x8 字库（字库由 `Docs/gen_font.py` 生成） | B |
| `BSP/bsp_flash.c` | 内部 Flash 页擦写 + CRC16/32 | A |
| `BSP/bsp_key.c` / `bsp_audio.c` | 按键消抖 / ADC 音频 | B |
| `MID/mid_scan.c` | 206 点扫描、双缓冲快照、噪声底 | A |
| `MID/mid_judge.c` | 六级判定 + 25kHz 微调复扫 | A |
| `MID/mid_alarm.c` | 告警状态机（命中计数/CLOSED） | A |
| `MID/mid_station_db.c` | 白名单 A/B 双页持久化 | A |
| `MID/mid_log_ring.c` | 6 页环形日志 | A |
| `MID/mid_proto.c` | 组帧/解析/CRC16 | C |
| `MID/mid_net_at.c` | 上报节拍、断网缓存与补传 | C |
| `MID/mid_time.c` | 软时钟、夜间判断 | A |
| `Core/Src/app_tasks.c` | 五个任务 + 命令分发 | A |
| `Core/Src/app_console.c` | 串口命令行 | A |
| `HOST/pc_monitor/*.py` | TCP 服务端、瀑布图、帧编解码 | C |

---

## 5. 串口命令行（联调期最省时间的工具）

115200 8N1，直接敲命令回车，不分大小写。

| 命令 | 作用 |
|---|---|
| `HELP` | 命令表 |
| `STATUS` | 时间/网络/白名单/日志/内存全打印 |
| `SCAN` | 立即扫一轮 |
| `DUMP` | 把最近一轮频谱打成 CSV（贴 Excel 就能画图） |
| `THR 4` | 改判定门限（1~15；**默认 4**） |
| `HITS 1` | 改“连中几轮升级 ALARM”（1~9；**默认 3 轮**）。演示想立刻出告警可设 1，之后 `HITS 3` 改回 |
| `ALM 934` | 查 93.4 MHz 当前的告警状态（IDLE/SUSPECT/ALARM/CLOSED）与命中计数（诊断用） |
| `PERIOD 30` | 改扫描周期（秒；**默认 30s**，单轮扫描约 4.5s） |
| `TUNE 934` | “听台”模式：TEA5767 停在 93.4MHz、暂停自动扫描（耳机插模块 LOUT/ROUT 可听）；`TUNE 0` 或 `SCAN` 退出 |
| `MONITOR` | 不重建库，直接用现有白名单切回监测模式（=跳过等待 6 轮；白名单为空会拒绝） |
| `WL` | 列出白名单 |
| `WL ADD 981 5 15` | 新增 98.1MHz，场强区间 5~15 |
| `WL DEL 981` | 删除 |
| `WSAVE` | 写入 Flash（A/B 双页） |
| `WLOAD` | 丢弃内存改动，从 Flash 重读 |
| `LOG 20` | 打印最近 20 条告警记录 |
| `LOGCLR` | 清空日志 |
| `DBG` | 白名单双页自检（哪页有效、CRC 对不对） |
| `NET ssid pass <PC_IP> 8080` | 现场改网，不用重烧（IP 随热点变化，用 ipconfig 查）|
| `NETSTAT` | 网络与上报统计 |
| `RESET` | 软复位 |

**典型第一次上电的自检顺序：**

```
STATUS        → 看 uptime 在涨、heap free 正常
SCAN          → 看它扫一轮要多久（记下这个数，报告里要写）
DUMP          → 把 CSV 存下来，确认本地强台的场强明显高于底噪
WL ADD ...    → 把实测的合法台录进去
WSAVE         → 断电重启，再 STATUS 确认白名单还在（这是掉电安全验证）
NET ...       → 配网，看 NETSTAT 里 state 变 ONLINE
```

### 5.1 两种工作模式：建库期 / 监测期（这是本题最要紧的一次操作）

程序只有两种状态，**靠名字就能在串口上认出来**：

| 模式 | 特征 | 在干什么 |
|---|---|---|
| `BUILD` | 日志打 `[BUILD] n rounds collected` | 只扫描 + 统计候选台，**一条告警都不产生** |
| `MONITOR` | 日志打 `ALARM 98.7 MHz ...` | 拿白名单判定，出告警、写日志、上报 |

**什么时候进入建库期？** 上电时自动判断，不用你操作：

```
上电 → db_init() 读 Flash 两页
        ├─ 有有效页且 flags.bit0=1  → 直接进 MONITOR
        └─ 没页 / 没提交过           → wl_load_default() + flags=0 → 进 BUILD
```

也就是说：**一块新板子第一次上电，一定是建库期**，不会满屏误报。
监测期内随时可以打 `BUILD` 回到建库期重来。

**建库的标准流程（真要照着做一遍）：**

```
（先对时，让"白天/夜间"这列有意义）
NET <ssid> <pass> <本机IP> <端口>     或者让 server.py 接上自动下发
PERIOD 60               把扫描周期临时调到 60s，半小时就能攒 30 轮
BUILD                   进建库期，统计清零
   ...等 30~60 轮（约 0.5~1 小时，覆盖白天不同时段）...
CAND                    打印候选表：频点 / 命中轮数 / 场强区间 / 白天 / 夜间
COMMIT 60               ≥60% 轮次出现过的候选写入白名单，自动切 MONITOR
STATUS                  确认 mode=MONITOR、wl=N
WSAVE                   其实 COMMIT 内部已经存过，这步用来复核
```

`CAND` 的输出长这样（**这张表直接可以贴进报告**）：

```
candidates: 23 (from 34 rounds, min_hits=60%)
idx  freq    hits  lv[min..max]  day night
 0   881    32     6..11         1   0
 1   955    34     8..13         1   0
 2   981    33     9..14         1   0
...
```

`CAND 80` 可以换个门槛看同一批数据（门槛越高越保守）。**`CAND` 与 `COMMIT` 必须用同一个门槛**，
否则会出现"表里 20 条、只写进 15 条"的灵异现象——所以 `COMMIT` 时会打印实际用的门槛。

**建错了想彻底重来：**

```
WLCLEAR       清空白名单（只在 RAM 里）
WSAVE         写进 Flash，否则重启又回来
BUILD         顺便把建库统计也清零
```

**三条必须写进报告、也必须在答辩时说得出来的设计取舍：**

1. **候选判定要"找峰"**：只有比左右各 100 kHz 都强的点才算台。
   强台的裙边会糊到邻频，不做这步，一个台会被记成三个台，白名单直接翻倍。
2. **提交时"允许播出时段"默认填 0–0 = 全天允许**。
   这一条是防止自伤：合法台若 24 小时播，你硬把窗口设成 6:00–24:00，
   凌晨就会把正经台判成"夜间冒用"。只有在**实测确认**某台确实有停播时段时，
   才用 `WL SETWIN` 或 `WL ADD` 收窄。
3. **建库门槛是 60% 轮次**：低于这个值的点多半是偶发干扰或邻频泄漏，不该进白名单。
   门槛可调：`COMMIT 80` 更严格（可能漏台），`COMMIT 40` 更宽松（可能混入干扰）。

> 🚨 **建库期最大的坑：环境必须是"干净"的。**
> 建库期程序不告警，但**照样在统计**。如果你这时开着屏蔽盒里的发射器、
> 或者旁边有人在用无线麦克风，它的频点会被当成"常见信号"写进白名单，
> 之后这个黑电台就永远报不出来了。
> 正确顺序是：**先建库（干净环境）→ 再注入测试（验证能报）**。

**建库期的验收标准**（做完打勾）：

- [ ] `CAND` 里出现的频点，都是人耳能听出内容的真实广播台
- [ ] 每个候选的场强区间不宽于 6 级（宽了就说明读数不稳，要加大驻留时间）
- [ ] `COMMIT` 后重启，`MODE` 显示 `MONITOR`，`WL` 条目数与提交时一致
- [ ] 屏蔽盒内注入 98.7 MHz 后，**能**告警；不注入时连续 12 小时**不**告警

> 🚨 **建库期最大的坑：环境必须是干净的。**
> 建库期程序不告警，但**照样在统计**。如果这时开着屏蔽盒里的发射器，
> 或者旁边有人在用无线麦克风，那个频点会被当成"常见信号"写进白名单，
> 之后这个黑电台就**永远报不出来**了。
> 正确顺序是：先建库（干净环境）→ 再注入测试（验证能报）。

> ⚠️ 别跳过建库直接 `WL ADD` 三条就开始表演。老师第一个问题就会是
> "你这三个频点怎么来的、场强上下限凭什么定这个数"——`CAND` 表就是答案。

### 5.2 上位机界面：建库按钮在哪

界面就是 `HOST/pc_monitor/ui.py`，启动：

```bash
cd HOST/pc_monitor
python ui.py                  # 监听 8080，等节点连上来
python ui.py --topmost        # 演示时窗口置顶
python ui.py --fake           # 没有硬件的自测模式（自己造帧）
```

窗口分四块（截图见 `Docs/ui_window.png`）：

```
┌─────────────────────────────────────────────┬──────────────┐
│  瀑布图（87.5~108MHz × 时间，颜色=场强）      │ 节点状态      │
│                                             │  节点/帧数/   │
├─────────────────────────────────────────────┤  CRC错/底噪   │
│  88  90  92  94  96  98 100 102 104 106 108 │              │
├─────────────────────────────────────────────┤ 控制          │
│  告警列表（最新在上，带判据中文解释）          │  立即扫描     │
│                                             │  上报频谱     │
│                                             │  上报时间     │
│                                             ├──────────────┤
│                                             │ 建库流程      │
│                                             │ ① 进入建库期  │ ← 绿
│                                             │ ② 提交白名单  │ ← 黄
│                                             │  清空白名单   │ ← 红
└─────────────────────────────────────────────┴──────────────┘
```

**「建库流程」三颗按钮在窗口右下角**，就是建库的全部操作：

| 按钮 | 下发帧 | 固件动作 | 串口能看到 |
|---|---|---|---|
| ① 进入建库期 | `$CMD,BUILD` | 统计清零、停告警、`flags=0` 落盘 | `BUILD mode: alarms off ...` |
| ② 提交白名单 | `$CMD,COMMIT,60` | 候选写库、`flags=1` 落盘、切 MONITOR | `committed N station(s), now MONITOR mode` |
| 清空白名单 | `$CMD,WLCLEAR` | 清 RAM 表（**需再点一次 ② 或串口 `WSAVE` 才落盘**） | `whitelist cleared by host` |

**前提：节点必须在线。** 右侧「节点」计数必须 ≥ 1（说明 ESP8266 已连上本机 TCP）。
如果点按钮后告警列表出现 `[未发出] 没有节点连接`，说明网络没通，先去串口 `NETSTAT` 看状态。

演示时的正确顺序（全部在界面上点）：

1. 确认右侧「节点: 1」
2. 点 **① 进入建库期** → 告警列表出现 `[已下发] BUILD -> 1 个节点`
3. 等 30 分钟（扫描周期 60s 时约 30 轮），瀑布图会一直刷新
4. 串口 `CAND` 核对候选表（表格类输出走串口，界面只看图形）
5. 点 **② 提交白名单** → 串口出现 `committed ...`
6. 断电重启，串口确认 `MONITOR mode`
7. 屏蔽盒里开 98.7 MHz 发射器 → 界面上应弹出红色告警行

### 5.3 配网与断线自愈

**配网参数会存进 Flash**：`NET <ssid> <pass> <ip> <port>` 执行后除了改 RAM，还会把参数写进
白名单页尾部的保留区（76 字节，白拿 A/B 双页 + CRC 的掉电保护）。上电时优先用存的，
没有才用 `app_config.h` 里的默认值：

```
[  0.8] I/DB    net config loaded: ssid=MyWiFi ip=192.168.1.100 port=8080
[  0.9] I/APP   net cfg from flash: ssid=MyWiFi -> 192.168.1.100:8080
```

所以**现场配一次网，之后断电重启不用重配**。

**断线自愈的四条机制**（都是实测容易踩的点，已实现）：

| 机制 | 触发 | 行为 |
|---|---|---|
| `CLOSED` 事件 | 对端正常关闭 | 立刻进 BACKOFF |
| 静默死链检测 | 90s 内既没收包也没发送成功 | 主动 `AT+CIPCLOSE` 再重连（对端关机/拔网线时不会发 FIN） |
| 指数退避 | 每次重连失败 | 2/4/8/16/32s，不会疯狂重连把路由踢掉 |
| 重连前 `CIPCLOSE` | 每次进 BACKOFF | 避免 `AT+CIPSTART` 回 `ALREADY CONNECTED` |

**波特率自适应**：先按 115200 发 `AT`，2 秒没回就切 9600 再试一次（老固件默认 9600），
日志会打 `no AT reply at 115200, retry at 9600`。

---

一帧一行，ASCII，换行分隔：

```
$FMM,<ver>,<devid>,<seq>,<ts>,<TYPE>,<payload...>*<CRC16>\r\n
```

| 字段 | 说明 |
|---|---|
| ver | 协议版本，当前 1 |
| devid | 节点号，两位数字（多节点时区分） |
| seq | 帧序号，0~65535 循环，用于去重与补传 |
| ts | Unix 秒（未对时则是上电秒数） |
| type | `HB` 心跳 / `SPEC` 频谱 / `EVT` 告警 / `ACK` 确认 |
| CRC16 | CCITT（多项式 0x1021，初值 0xFFFF），覆盖 `$` 到 `*` 之前 |

示例：

```
$FMM,1,01,231,1733558400,SPEC,103,8,9,8,7,...*A3F1
$FMM,1,01,232,1733558460,EVT,987,12,8,0x23,2,45*A3F2
```

下行命令（上位机 → 节点）：

```
$CMD,SCAN*CRC         立即扫描
$CMD,THR,6*CRC        改门限
$CMD,PERIOD,300*CRC   改周期
$CMD,WLADD,981,5,15*CRC
$CMD,WLDEL,981*CRC
$CMD,REPORT*CRC       立即上报频谱
$CMD,TIME,1733558400*CRC   对时（server.py 在节点接入时自动发一次）
```

> **关于 SPEC 帧里的点数**：206 个点用十进制逗号拼起来约 600 字节，超过一帧上限，
> 所以固件自动**每 2 点取 1**，帧里是 `SPEC,103,...`。
> 上位机必须按比例重采样回 206 格（`ui.py` 的 `push_row()` 已经这么处理），
> 绝对不能"补零到 206"，否则右半个屏幕是全黑的——这是联调时很容易踩的坑。

CRC 用 `HOST/pc_monitor/proto.py` 里的实现，固件里是 `bsp_crc16()`，两边用同一组测试向量验证过。

---

### 5.4 上位机把什么落盘

`python ui.py` / `python server.py` 会在 `HOST/pc_monitor/data/` 下写两个 CSV：

| 文件 | 内容 | 用途 |
|---|---|---|
| `frames.csv` | 每帧一行：`wall_time,devid,seq,ts,type,summary` | 事件流水（HB / SPEC / EVT / TXT） |
| `spectrum.csv` | **每轮频谱一行**：`wall_time,ts,floor` + 206 个频点电平，列名 `87.5MHz`…`108.0MHz` | 对应任务书"记录节目频道电平"，Excel 直接画曲线 |

两个文件都追加写，不覆盖历史。`data/` 已在 `.gitignore` 里，不进仓库。

