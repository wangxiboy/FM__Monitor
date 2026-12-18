# -*- coding: utf-8 -*-
"""生成《FM_Monitor 工程说明：代码清单 · 使用手册 · 洞洞板接线》"""
import os
from docx.shared import Pt, Cm
from docx.enum.text import WD_ALIGN_PARAGRAPH
from docx.enum.section import WD_SECTION, WD_ORIENT
from docx_kit import (new_document, para, h1, h2, h3, bullet, code, table,
                      note, title_block, ACCENT, GREY, HEI)

OUT = r"D:\A_Projects\WORK\Word\FM_Monitor\Docs\FM_Monitor_工程说明.pdf"
DOCX = r"D:\A_Projects\WORK\Word\FM_Monitor\Docs\FM_Monitor_工程说明.docx"
IMG_WIRING = r"D:\A_Projects\WORK\Word\FM_Monitor\Docs\wiring.png"
IMG_UI = r"D:\A_Projects\WORK\Word\FM_Monitor\Docs\ui_window.png"

doc = new_document()

# ============================================================== 封面
title_block(doc,
            "通信 2024 级「嵌入式设计」课程设计 · 选题 C",
            "FM 黑电台监测节点 · 工程说明",
            "代码清单 · 使用手册 · 洞洞板接线",
            "STM32F103C8T6 + TEA5767 + ESP-01S + 0.96\" OLED + MicroSD　｜　FreeRTOS 10.5.1")

para(doc, "本文件解决三个问题：这个工程里到底有哪些代码（每个文件干什么）、拿到手怎么用（编译/烧录/命令/上位机/建库）、"
          "洞洞板上怎么连线（逐针接线表 + 接线图 + 电源与焊接顺序）。"
          "所有引脚、地址、参数都从 Core/Inc/app_config.h 读出，与源码逐条一致。",
     size=10, indent_first=0.74, after=8)

table(doc, ["总览", "数值"], [
    ["手写文件", "51 个 C 源/头（.c 27 + .h 24）+ 3 个上位机脚本，约 8256 行"],
    ["Flash 占用", "43980 B / 56 KB（76.7%）"],
    ["RAM 占用", "16160 B / 20 KB（78.9%）"],
    ["编译状态", "arm-none-eabi-gcc 7.3.1，0 error 0 warning"],
    ["分层检查", "python Docs/check_layers.py 全项通过"],
    ["硬件验证", "⚠ 尚未上板，13 项待实测（见第四章）"],
], [3.4, 13.0], size=9, first_col_bold=True)

# ============================================================== 一、代码清单
h1(doc, "一", "代码清单：51 个 C 源/头文件分别是什么")

h2(doc, "1.1 分层结构")
code(doc, """HOST   HOST/pc_monitor/{server,ui,proto}.py   上位机：TCP 服务端 + 瀑布图 + 帧编解码
  ▲ │  TCP，只有"帧格式"这一个契约
  │ ▼
APP    Core/Src/{main,app_tasks,app_console,app_report,log,fmt,stm32f10x_it}.c
  │    六个任务 + 命令分发 + 文本报告；不放算法、不碰寄存器
  ▼
MID    MID/mid_{scan,judge,alarm,station_db,log_ring,wl_build,time,proto,net_at}.c
  │    纯 C，不 include 任何硬件头文件，可在 PC 上单测
  ▼
BSP    BSP/bsp_{tea5767,esp8266,oled,key,flash,audio,sdcard}.c
  │    只调 hw_port_*，不碰寄存器
  ▼
PORT   Port/{hw_port_stm32f1,os_port_freertos,syscalls}.c
  │    唯一碰 STM32 外设 / 唯一 include FreeRTOS
  ▼
HW     ThirdParty/{CMSIS,StdPeriph,FreeRTOS}   （第三方，禁改）""")

h2(doc, "1.2 配置层（5 个）")
table(doc, ["文件", "行数", "里面是什么"], [
    ["Core/Inc/app_config.h", "~150", "全部可调参数：频段、驻留、阈值、容量、引脚、任务栈、网络默认值、功能开关"],
    ["Core/Inc/common.h", "~150", "跨模块结构体 spectrum_t / wl_entry_t / alarm_t / cmd_t、错误码、模式与事件位"],
    ["Core/Inc/app.h", "~40", "应用层对外接口 + 文本报告的 emit 回调类型"],
    ["Core/Inc/fmt.h + Src/fmt.c", "~230", "自制 snprintf（不依赖 newlib printf，换 IDE 表现一致）"],
    ["Core/Inc/log.h + Src/log.c", "~110", "分级日志 E/W/I/D，带毫秒时间戳与模块前缀"],
], [4.6, 1.4, 10.4], size=9, first_col_bold=True)

h2(doc, "1.3 驱动层 BSP（7 个模块，14 个文件）")
table(doc, ["模块", "文件 / 行数", "职责", "状态"], [
    ["TEA5767", "bsp_tea5767.c/.h  266", "调谐、读场强/IF/立体声、总线死锁恢复、kHz 粒度细调、mock", "完整"],
    ["ESP8266", "bsp_esp8266.c/.h  437", "AT 五状态机、双波特率探测、+IPD 定长、静默死链检测、配网落盘", "完整"],
    ["OLED", "bsp_oled.c/.h  192\n+ Core/Src/oled_font.c 100", "SSD1306 软件 I²C、1KB 显存、6×8 字库（脚本生成）", "完整"],
    ["Flash", "bsp_flash.c/.h  104", "内部 Flash 页擦写、CRC16/32、越界断言", "完整"],
    ["按键", "bsp_key.c/.h  91", "20ms 消抖、短按/长按", "完整"],
    ["音频", "bsp_audio.c/.h  69", "ADC 8kHz + DMA 双缓冲回调", "🟡 开关默认关"],
    ["SD 卡", "bsp_sdcard.c/.h  216", "SPI 模式扇区读写（CMD0/8/ACMD41/17/24）", "🟡 无 FatFs"],
], [2.2, 5.0, 7.4, 1.8], size=8.5, first_col_bold=True)

h2(doc, "1.4 业务层 MID（9 个模块，18 个文件）")
table(doc, ["模块", "文件 / 行数", "职责"], [
    ["扫描", "mid_scan.c/.h  159", "206 点遍历、20ms 驻留、三次取中值、双缓冲快照、噪声底（30% 分位）"],
    ["判定", "mid_judge.c/.h  189", "六级规则打分、25kHz 微调复扫找真实频点、每轮限制复扫次数"],
    ["告警", "mid_alarm.c/.h  164", "IDLE→SUSPECT→ALARM→CLOSED 状态机、206 点命中计数"],
    ["白名单", "mid_station_db.c/.h  294", "A/B 双页 + CRC + 回读校验、模式位、网络配置块（同页尾部）"],
    ["日志", "mid_log_ring.c/.h  268", "6 页 × 63 条环形日志、翻页才擦、上电扫页恢复"],
    ["建库", "mid_wl_build.c/.h  215", "每频点统计命中率/场强区间/昼夜标志、找峰筛候选、一键提交"],
    ["时间", "mid_time.c/.h  98", "软时钟 + 上位机对时 + 夜间判断"],
    ["协议", "mid_proto.c/.h  349", "组帧/解析/CRC16-CCITT、TXT 文本帧"],
    ["网络节拍", "mid_net_at.c/.h  280", "心跳/频谱/告警上报、断网缓存补传、TXT 队列"],
], [2.2, 4.6, 9.6], size=8.5, first_col_bold=True)

h2(doc, "1.5 应用层与端口层")
table(doc, ["文件", "行数", "职责"], [
    ["Core/Src/main.c", "53", "自检 → 建任务 → 启调度器"],
    ["Core/Src/app_tasks.c", "502", "六个任务、命令分发、工作模式（建库/监测）、看门狗启用"],
    ["Core/Src/app_console.c", "310", "串口命令行 22 条"],
    ["Core/Src/app_report.c", "110", "状态/候选表/白名单报告，串口与网络共用同一份格式"],
    ["Core/Src/stm32f10x_it.c", "78", "HardFault 现场转储、RTOS 钩子"],
    ["Port/hw_port_stm32f1.c", "801", "时钟/USART/I²C/SPI/ADC+DMA/Flash/IWDG/DWT 全部寄存器级实现"],
    ["Port/os_port_freertos.c", "230", "任务/队列/互斥/事件/临界区/堆统计"],
    ["Port/syscalls.c", "56", "newlib 桩（_write/_sbrk 等），不依赖 nosys.specs"],
], [4.6, 1.4, 10.4], size=9, first_col_bold=True)

h2(doc, "1.6 上位机与工程文件")
table(doc, ["文件", "行数", "职责"], [
    ["HOST/pc_monitor/server.py", "~350", "TCP 服务端、帧校验、CSV 落盘、命令行"],
    ["HOST/pc_monitor/ui.py", "~285", "瀑布图 + 告警列表 + 节点回传 + 9 颗按钮"],
    ["HOST/pc_monitor/proto.py", "~145", "帧编解码（与固件 CRC 对齐，含自测）"],
    ["Makefile / build.ps1 / STM32F103C8Tx_FLASH.ld", "409", "GCC 构建与链接脚本（数据区 8KB 已锁）"],
    ["MDK-ARM/FM_Monitor.uvprojx + .sct", "—", "Keil 工程（8 分组 46 文件）与分散加载"],
    ["Docs/check_layers.py", "~200", "分层纪律检查器（越层/malloc/栈预算/开关）"],
    ["Docs/gen_wiring2.py", "~230", "本文档接线图的生成脚本（引脚从 app_config.h 读）"],
], [5.4, 1.4, 9.6], size=9, first_col_bold=True)

# ============================================================== 二、怎么用
h1(doc, "二", "怎么用：从编译到跑起来")

h2(doc, "2.1 编译（两条路任选）")
h3(doc, "路线 A：GCC（已验证，推荐）")
code(doc, """# 需要 arm-none-eabi-gcc 与 make
cd FM_Monitor
.\\build.ps1              # 一键编译，产物在 Build\\
.\\build.ps1 -Clean       # 彻底重编

# 产物
Build\\FM_Monitor.hex     # 烧录用这个
Build\\FM_Monitor.bin
Build\\FM_Monitor.map     # 查内存与符号""")
h3(doc, "路线 B：Keil MDK5")
para(doc, "双击 MDK-ARM\\FM_Monitor.uvprojx，F7 编译。工程里已配好器件 STM32F103C8、8 个分组、"
          "头文件路径、宏定义（USE_STDPERIPH_DRIVER, STM32F10X_MD, HSE_VALUE=8000000）、分散加载文件。"
          "注意：不要开 MicroLIB，也不要勾 \"Use Memory Layout from Target Dialog\"。", indent_first=0.74)

h2(doc, "2.2 烧录")
table(doc, ["方式", "接线", "操作"], [
    ["ST-Link（推荐）", "SWDIO→PA13，SWCLK→PA14，GND，3.3V", "STM32CubeProgrammer 选 Build\\FM_Monitor.hex → Download"],
    ["USB-TTL 串口 ISP", "PA9/PA10 + BOOT0=1", "FlyMcu / STM32CubeProgrammer 的 UART 模式，烧完把 BOOT0 跳回 0"],
], [3.0, 5.6, 7.8], size=9, first_col_bold=True)

h2(doc, "2.3 上电后应该看到什么")
code(doc, """[  0.000] I/LOG   ==============================================
[  0.001] I/LOG    FM black-station monitor  v1.0.0  hw=F103C8+5767
[  0.002] I/LOG    sysclk = 72000000 Hz
[  0.003] I/APP   ---- self test ----
[  0.004] I/APP   TEA5767 @0x60 : OK              ← 不是 OK 就先查接线
[  0.005] I/APP   whitelist: 0 entries, page A(seq=0,cnt=0,ok=0) B(...)
[  0.006] I/APP   log ring: 0 records, 0 pages used
[  0.010] I/APP   whitelist not committed yet -> BUILD mode    ← 第一次上电必进建库
[  0.011] I/APP     collect several rounds, then:  CAND  /  COMMIT
[  0.020] I/APP   tasks created, heap free = xxxx bytes
[  0.021] I/APP   watchdog enabled (2000 ms)
[  0.022] I/LOG   starting scheduler ...
[  0.100] I/SCAN   ... 开始扫第一轮（约 5 秒）""")

h2(doc, "2.4 串口命令（115200 8N1，不分大小写）")
table(doc, ["组", "命令", "作用"], [
    ["状态查询", "STATUS / MODE / DBG / NETSTAT", "运行状态、当前模式、白名单双页自检、网络统计"],
    ["扫描", "SCAN / DUMP", "立即扫一轮；把最近一轮频谱打成 206 行 CSV"],
    ["建库", "BUILD / CAND [pct] / COMMIT [pct]", "进建库期；看候选表；提交为白名单并转监测"],
    ["白名单", "WL / WL ADD f [lo] [hi] / WL DEL f / WSAVE / WLOAD / WLCLEAR",
     "列出、增删、落盘、重载、清空（WLCLEAR 后要 BUILD 或 WSAVE 才落盘）"],
    ["参数", "THR 1-15 / PERIOD 10-3600", "改判定门限 / 改扫描周期"],
    ["日志", "LOG [n] / LOGCLR", "打印最近 n 条告警 / 清空"],
    ["网络", "NET ssid pass ip port", "现场配网，**配置会存进 Flash，断电不丢**"],
    ["其他", "RESET / HELP", "软复位 / 命令表"],
], [2.0, 5.6, 8.8], size=8.5, first_col_bold=True)

h2(doc, "2.5 上位机")
code(doc, """cd HOST\\pc_monitor
python ui.py                # 正常：监听 8080，等节点连上来
python ui.py --topmost      # 演示：窗口置顶
python ui.py --fake         # 没板子时看界面（自己造帧）""")
if os.path.exists(IMG_UI):
    doc.add_picture(IMG_UI, width=Cm(15.6))
    doc.paragraphs[-1].alignment = WD_ALIGN_PARAGRAPH.CENTER
    para(doc, "图 1　上位机界面：左侧瀑布图 + 告警列表 + 节点回传，右侧状态与按钮",
         size=9, align=WD_ALIGN_PARAGRAPH.CENTER, color=GREY, after=8)

para(doc, "右侧三个区：节点状态（连上几个节点/帧数/CRC 错/噪声底）、控制（扫描、上报、看状态、看候选表、看白名单）、"
          "建库流程（① 进入建库期 / ② 提交白名单 / 清空白名单）。按钮下发的是和串口完全一致的命令，走 TCP。",
     indent_first=0.74)

h2(doc, "2.6 建库七步（第一次上电必做）")
table(doc, ["步", "在哪做", "做什么", "看到什么"], [
    ["1", "串口", "确认 TEA5767 : OK", "自检四行都是 OK"],
    ["2", "串口", "SCAN → DUMP", "206 行 CSV，强台明显高于底噪"],
    ["3", "串口", "NET <ssid> <pass> <本机IP> 8080", "NETSTAT 里 state 变 ONLINE（配置已存 Flash）"],
    ["4", "界面或串口", "PERIOD 60 → BUILD", "串口开始打 [BUILD] n rounds collected"],
    ["5", "等 30 分钟", "什么都不用做", "约 30 轮；界面瀑布图持续刷新"],
    ["6", "串口或界面", "CAND → 人耳核对", "候选表：频点/命中轮数/场强区间/昼夜"],
    ["7", "界面或串口", "COMMIT 60", "串口出 committed N station(s)，模式转 MONITOR"],
], [0.8, 2.4, 6.4, 6.8], size=8.5, align_center_cols=(0,), first_col_bold=True)

note(doc, "建库环境必须干净：建库期程序不告警，但照样在统计。此时若开着屏蔽盒里的发射器，"
          "它的频点会被当成\"常见信号\"写进白名单，之后这个黑电台永远报不出来。",
     label="最容易犯的错")

h2(doc, "2.7 故障对照")
table(doc, ["现象", "最可能原因", "处理"], [
    ["串口全无输出", "波特率不对 / TX-RX 接反 / 没共地", "量 PA9 有无波形，确认 115200"],
    ["自检 TEA5767 NOT FOUND", "I²C 没接 / 模块没供电", "量模块 +5V 与 GND；PB6/PB7 静止应为模块提供的电平"],
    ["反复重启", "看门狗 2s 超时（某任务卡死）", "看最后一条日志停在哪"],
    ["ESP silent 循环", "供电不足 / CH_PD 未拉高 / TX-RX 接反", "独立 3.3V，量 CH_PD=3.3V"],
    ["满屏误报", "门限太低 / 没建白名单", "THR 7，先建库再开判定"],
    ["OLED 花屏", "软件 I²C 太快", "swi2c_delay 的 3µs 改 5µs"],
    ["白名单重启丢失", "忘了 WSAVE / 没 COMMIT", "DBG 看双页状态"],
], [4.4, 5.4, 6.6], size=8.5, first_col_bold=True)

# ============================================================== 三、接线
h1(doc, "三", "洞洞板接线")

h2(doc, "3.1 物料清单")
table(doc, ["序号", "物料", "数量", "参考价", "备注"], [
    ["1", "STM32F103C8T6 最小系统板（Blue Pill）", "1", "15 元", "自带 8MHz 晶振与 3.3V LDO"],
    ["2", "TEA5767 FM 收音模块", "1", "12 元", "I²C 地址 0x60，有的模块自带 LDO 与上拉"],
    ["3", "ESP-01S（ESP8266，8 针）", "1", "10 元", "AT 固件，出厂多为 115200"],
    ["4", "0.96″ OLED（SSD1306，I²C）", "1", "9 元", "4 针：GND/VCC/SCL/SDA，地址 0x3C 或 0x3D"],
    ["5", "MicroSD 卡模块（SPI）", "1", "10 元", "可选，做音频取证时才用"],
    ["6", "AMS1117-3.3 稳压", "2", "2 元", "一路给数字、一路单独给 ESP"],
    ["7", "电解电容 470µF / 100µF", "各 2", "2 元", "ESP 与 FM 支路各一组"],
    ["8", "陶瓷电容 100nF", "6", "1 元", "每个模块电源脚就近放"],
    ["9", "电感 10µH", "1", "1 元", "串在 TEA5767 供电上做 LC 滤波"],
    ["10", "电阻 4.7kΩ / 10kΩ / 330Ω", "2/3/2", "1 元", "I²C 上拉 / ESP 上拉 / LED 限流"],
    ["11", "洞洞板 5×7cm", "1", "2 元", "双面镀锡板更好焊"],
    ["12", "排针排母、细导线若干", "—", "5 元", "建议用杜邦线先验证再焊"],
    ["13", "5V/2A 电源适配器", "1", "12 元", "峰值电流要够 ESP"],
    ["14", "金属屏蔽盒 + 车载 MP3 发射器", "各 1", "35 元", "**演示用**，所有发射测试必须在盒内"],
], [1.0, 6.6, 1.2, 1.6, 6.0], size=8, align_center_cols=(0, 2, 3))

h2(doc, "3.2 接线总表（逐针照抄）")
para(doc, "这张表是焊接时的唯一依据。焊接前建议先用杜邦线按此表全部接一遍并验证功能，确认无误再上板焊接。",
     indent_first=0.74, size=9.5)
table(doc, ["模块", "模块引脚", "接到哪里", "线色建议", "说明"], [
    ["TEA5767", "+5V", "5V（板载 LDO）", "红", "丝印写 +5V，按丝印接；PB6/PB7 是 5V 容忍脚，模块自带上拉也安全，不要再并 3.3V 上拉"],
    ["TEA5767", "GND", "GND", "黑", ""],
    ["TEA5767", "SCL（丝印 SLC）", "PB6", "黄", "模块丝印把 SCL 印成了 SLC，接这一脚"],
    ["TEA5767", "SDA", "PB7", "绿", "硬件 I²C1，100kHz"],
    ["TEA5767", "LOUT/ROUT", "耳机插座", "—", "可选，用于人工确认\"这个台有没有内容\""],
    ["TEA5767", "ANT", "75cm 导线", "—", "1/4 波长，竖直架高，远离电源"],
    ["OLED", "VCC / GND", "3.3V_A / GND", "红/黑", "模块自带 4.7k 上拉；地址 0x3C，代码也会自动试 0x3D"],
    ["OLED", "SCL", "PB8", "蓝", "**软件** I²C（与 FM 物理隔离）"],
    ["OLED", "SDA", "PB9", "白", ""],
    ["ESP-01S", "3V3", "3.3V_B", "红", "**独立 LDO**，470µF + 100nF；排针 2×4，另一排是 GND/GPIO2/GPIO0/RXD"],
    ["ESP-01S", "GND", "GND", "黑", ""],
    ["ESP-01S", "TX", "PA3（MCU 的 RX）", "橙", "交叉！模块 TX 接 MCU RX"],
    ["ESP-01S", "RX", "PA2（MCU 的 TX）", "棕", ""],
    ["ESP-01S", "CH_PD", "PB13 + 10kΩ 上拉到 3.3V_B", "紫", "不接必不工作"],
    ["ESP-01S", "RST", "PB12 + 10kΩ 上拉到 3.3V_B", "灰", "可由 MCU 硬复位"],
    ["ESP-01S", "GPIO0", "10kΩ 上拉到 3.3V_B", "—", "高电平=运行模式；接地=下载模式"],
    ["ESP-01S", "GPIO2", "悬空", "—", "不要接地"],
    ["MicroSD", "VCC / GND", "3.3V_A / GND", "红/黑", "1GB 卡是 SDSC（字节寻址），代码自动识别"],
    ["MicroSD", "SCK / MISO / MOSI", "PA5 / PA6 / PA7", "蓝/绿/黄", "SPI1，9MHz"],
    ["MicroSD", "CS", "PA4", "白", "软件片选；代码先 400kHz 初始化再提到 9MHz"],
    ["按键 1", "一端 / 另一端", "PB0 / GND", "—", "内部上拉，按下为低"],
    ["按键 2", "一端 / 另一端", "PB1 / GND", "—", ""],
    ["LED_RUN", "阳极 / 阴极", "PC13 → 330Ω → LED → 3.3V", "—", "低电平点亮（心跳 1Hz）"],
    ["LED_ALARM", "阳极 / 阴极", "PB5 → 330Ω → LED → GND", "—", "高电平点亮（告警）"],
    ["USB-TTL", "TX", "PA10（MCU 的 RX）", "橙", "调试口，115200"],
    ["USB-TTL", "RX", "PA9（MCU 的 TX）", "黄", ""],
    ["USB-TTL", "GND", "GND", "黑", "**必须共地**"],
    ["SWD", "SWDIO / SWCLK", "PA13 / PA14", "—", "烧录与调试"],
    ["SWD", "GND / 3.3V", "GND / 3.3V_A", "黑/红", "ST-Link 可给板子供电"],
    ["音频（可选）", "TEA5767 音频输出", "PA1（ADC1_IN1）", "—", "串 1µF 隔直 + 1.65V 偏置（两 10k 分压 + 100nF）"],
], [2.2, 2.8, 5.4, 2.2, 5.6], size=7.5, first_col_bold=True)

h2(doc, "3.3 接线图")
if os.path.exists(IMG_WIRING):
    doc.add_picture(IMG_WIRING, width=Cm(16.2))
    doc.paragraphs[-1].alignment = WD_ALIGN_PARAGRAPH.CENTER
    para(doc, "图 2　洞洞板接线图（引脚与 Core/Inc/app_config.h 逐条一致）",
         size=9, align=WD_ALIGN_PARAGRAPH.CENTER, color=GREY, after=8)

h2(doc, "3.4 电源分配（最容易出错的地方）")
code(doc, """5V/2A ──┬── TEA5767（板载 LDO，丝印 +5V）
        ├── AMS1117 #1 ── 3.3V_A ── MCU / OLED / SD
        └── AMS1117 #2 ── 3.3V_B ── ESP-01S（只给它用）

每一路：输入 100µF 电解 + 输出 470µF 电解 + 100nF 陶瓷，就近放在 LDO 旁
5V 给 TEA5767 的支路再串 10µH + 100µF，压掉开关电源噪声（否则底噪被抬高，弱台收不到）
数字地与射频地：单点汇合到 LDO 的 GND，不要各自飞线""")
note(doc, "ESP-01S 峰值 300mA。如果图省事从最小系统板的 3.3V 脚取电，它会把板载 LDO 拉到 2.5V "
          "并周期性重启——典型现象是日志里每隔几十秒出现一次 ESP silent，然后重新握手。"
          "这是本项目最高频的硬件故障，务必独立供电。", label="必须独立供电")

h2(doc, "3.5 洞洞板分区与走线")
table(doc, ["区域", "放什么", "要点"], [
    ["电源区（一端）", "5V 输入、两个 AMS1117、大电容", "先焊好并量电压再接线；大电容靠板边，留出散热"],
    ["数字区（中间）", "STM32 最小系统、OLED、SD、按键、LED", "排针朝上，方便飞线；I²C 上拉集中在一处"],
    ["射频区（另一端）", "TEA5767 + 天线座", "天线尽量在板边、竖直；这一区下面不要走数字线"],
    ["接口区（板边）", "USB-TTL 排针、SWD 排针、ESP 排针", "ESP 用排母（可拔插），方便换固件版本"],
], [3.2, 6.0, 7.2], size=8.5, first_col_bold=True)
para(doc, "走线三条规矩：① 电源线用粗线（0.5mm 以上）走最短；② I²C 两条线尽量并行、短、不要绕;"
          "③ ESP 的地单独一根线回电源区，不要串在数字地上。", indent_first=0.74, size=9.5)

h2(doc, "3.6 焊接顺序（每一步都要能验证）")
table(doc, ["步", "焊什么", "怎么验证", "不过怎么办"], [
    ["1", "两路 LDO + 大电容 + 电源指示", "万用表量 3.3V_A / 3.3V_B 都是 3.30±0.1V，且对地不短路", "查 LDO 方向、地是否焊牢"],
    ["2", "STM32 最小系统 + USB-TTL + SWD 排针", "串口能打出开机 banner", "量 PA9 波形、共地、波特率"],
    ["3", "TEA5767 + 天线", "自检 TEA5767 : OK，SCAN 能看到本地台", "量 PB6/PB7 上拉、模块供电"],
    ["4", "OLED", "屏幕亮、显示页 0 状态", "调 swi2c 延时、量 0x3C 是否应答"],
    ["5", "ESP-01S + 上拉电阻", "串口看到 online -> ip:port", "量 CH_PD=3.3V、TX/RX 是否交叉、电流是否够"],
    ["6", "SD、按键、LED", "DUMP 出 CSV；按键能切页；心跳灯闪", "逐个排除，别一次全焊"],
], [0.9, 5.2, 6.4, 5.0], size=8, align_center_cols=(0,), first_col_bold=True)

h2(doc, "3.7 上电前用万用表测三样")
bullet(doc, "**3.3V_A 与 3.3V_B 对地电阻**：不能是 0Ω（短路）也不能是无穷大（没接到）")
bullet(doc, "**3.3V_B 与 3.3V_A 之间**：必须不通（两路独立，通了就是焊连）")
bullet(doc, "**PB6/PB7/PB8/PB9 对 3.3V 的电压**：静止时应为 3.3V（被上拉），不是 0V")

# ============================================================== 四、待验证
h1(doc, "四", "上板验证清单（13 项，全部还没做过）")
para(doc, "下面每一条都是代码里\"假设成立\"的地方。跑通之前，只能说\"代码写完了\"，不能说\"做完了\"。",
     indent_first=0.74, size=9.5)
table(doc, ["#", "验证什么", "通过标准"], [
    ["1", "时钟是否真跑到 72MHz", "启动日志 sysclk = 72000000 Hz"],
    ["2", "I²C1 认到 TEA5767", "自检 TEA5767 @0x60 : OK"],
    ["3", "软件 I²C 认到 OLED", "屏幕点亮且显示内容不花"],
    ["4", "一轮扫频耗时", "DUMP 前看 STATUS 的 last xxx ms，记录到报告"],
    ["5", "场强读数稳定性", "同一强台连读 10 次，极差 ≤ 2 级"],
    ["6", "内部 Flash 擦写", "WSAVE 后断电重启，DBG 显示双页正常、条目还在"],
    ["7", "六任务栈水位", "跑 10 分钟，stack free 各任务余量 ≥ 30%"],
    ["8", "看门狗不误触发", "连续跑 1 小时不重启"],
    ["9", "ESP AT 握手", "115200 下 2 秒内回 OK（否则自动退 9600）"],
    ["10", "ESP 收 +IPD 切帧", "PC 连发 20 条命令，节点全部正确响应"],
    ["11", "断网重连", "拔网线 1 分钟再插回，60 秒内恢复并补传"],
    ["12", "注入告警", "屏蔽盒内开 98.7MHz，30 秒内出 ALARM 且频点误差 ≤ 100kHz"],
    ["13", "24 小时长跑", "无 FAULT、无栈溢出、误报 ≤ 1 次"],
], [0.8, 6.4, 9.2], size=8.5, align_center_cols=(0,), first_col_bold=True)

para(doc, "—— 完 ——", size=9, color=GREY, align=WD_ALIGN_PARAGRAPH.CENTER, before=10)

doc.save(DOCX)
print("SAVED:", DOCX, os.path.getsize(DOCX))
