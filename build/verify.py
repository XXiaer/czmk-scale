#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
指南与源码一致性校验
====================
《电子秤傻瓜指南.md》里引用了串口提示文案、引脚号、标定参数和编译产物指标。
本脚本把指南里的每一条断言拿回源码/产物里核对，对不上就报错退出。

用法：
    python verify.py              校验 I2C 版（默认）
    python verify.py --parallel   校验并行直插版

退出码 0 = 全部一致；非 0 = 有对不上的地方（会逐条打印）。
"""

import os
import re
import sys

ROOT = os.path.dirname(os.path.abspath(__file__))
PROJ = os.path.dirname(ROOT)
SRC = os.path.join(PROJ, "src")
GUIDE = os.path.join(PROJ, "电子秤傻瓜指南.md")

FAIL = []
OK = 0

# ------------------------------------------------------------------
# 两种屏接法的差异，全部集中在这里
# ------------------------------------------------------------------
MODES = {
    "i2c": {
        "hex": "scale.hex",
        "mem": "scale_i2c.mem",
        "hex_lines": 359,
        "flash_bytes": 5564,
        "flash_last": "0x15BB",
        "stack_at": "0xba",
        "stack_bytes": "70",
        "verify_count": 116,
        "driver_c": "lcd1602_i2c.c",
        "driver_h": "lcd1602_i2c.h",
        # 该模式下 config.h 里生效的那一段引脚
        "pins": [
            ("HX711_SCK", "P2^4", "0xA4"),
            ("HX711_DT",  "P2^5", "0xA5"),
            ("LCD_SDA",   "P2^6", "0xA6"),
            ("LCD_SCL",   "P2^7", "0xA7"),
        ],
        # 该模式下 main.c 会打印的额外文案
        "strings": [
            "I2C device found, addr = 0x",
            "NO I2C device found! Check SDA/SCL wiring",
            "No EEPROM on this I2C bus, cal kept in RAM only",
        ],
    },
    "parallel": {
        "hex": "scale_parallel.hex",
        "mem": "scale_parallel.mem",
        "hex_lines": 338,
        "flash_bytes": 5213,
        "flash_last": "0x145C",
        "stack_at": "0xb6",
        "stack_bytes": "74",
        "verify_count": 133,
        "driver_c": "lcd1602_parallel.c",
        "driver_h": "lcd1602_parallel.h",
        "pins": [
            ("HX711_SCK", "P3^2", "0xB2"),
            ("HX711_DT",  "P3^7", "0xB7"),
        ],
        "strings": [
            "LCD ready (parallel 4bit), digsel=0x",
            "No EEPROM on parallel bus, cal kept in RAM only",
        ],
    },
}

# 两种模式都要有的公共文案
COMMON_STRINGS = [
    "===== 51 SCALE FW v1.0 =====",
    "Cal weight = ",
    "LCD ready",
    "Calibration loaded from EEPROM",
    "No saved calibration, please calibrate (K4)",
    "KEYS: K3=tare  K4=cal(zero/span)  K5=debug/cancel",
    "SER : z=zero  w=span  t=tare  d=debug  h=help",
    "CAL STEP 1: keep it EMPTY, press K3 when stable",
    "ZERO AD = ",
    "SPAN AD = ",
    "CAL done: 0g -> ",
    "SPAN ERROR",
    "TARE ignored: not calibrated yet",
    "TARE = ",
    "Calibration cancelled",
    "STEP1 EMPTY LOAD",
    "STEP2 PUT ",
    "NEED CALIBRATE",
]

# 两种模式都要有的公共引脚
COMMON_PINS = [
    ("KEY_TARE",  "P3^5", "0xB5"),
    ("KEY_CAL",   "P3^4", "0xB4"),
    ("KEY_DEBUG", "P3^3", "0xB3"),
    ("BUZZER",    "P3^6", "0xB6"),
]

# 两版驱动都必须提供的接口
DRIVER_API = [
    "void lcd_scan(",
    "unsigned char lcd_init(",
    "void lcd_clear(",
    "void lcd_goto(",
    "void lcd_puts(",
    "void lcd_putc_(",
    "void lcd_write_at(",
    "void lcd_backlight(",
    "unsigned char eeprom_read(",
    "unsigned char eeprom_write(",
]


def check(cond, msg):
    global OK
    if cond:
        OK += 1
    else:
        FAIL.append(msg)


def read(path):
    with open(path, "r", encoding="utf-8", errors="replace") as f:
        return f.read()


def read_bytes(path):
    with open(path, "rb") as f:
        return f.read()


def config_branch(src, parallel):
    """从 config.h 里取出该模式下真正生效的那一段（#if LCD_PARALLEL / #else）。"""
    m = re.search(r"#if\s+LCD_PARALLEL\b(.*?)#else\b(.*?)#endif", src, re.S)
    if not m:
        return ""
    return m.group(1) if parallel else m.group(2)


def main():
    parallel = "--parallel" in sys.argv
    mode = "parallel" if parallel else "i2c"
    cfg = MODES[mode]

    if not os.path.isfile(GUIDE):
        print("[失败] 找不到指南：%s" % GUIDE)
        return 1

    guide = read(GUIDE)
    src = ""
    for n in ("main.c", "hx711.c", "lcd1602_i2c.c", "lcd1602_i2c.h",
              "lcd1602_parallel.c", "lcd1602_parallel.h", "lcd1602.h",
              "uart.c", "config.h", "hx711.h", "uart.h", "lcd_mode.h"):
        p = os.path.join(SRC, n)
        if os.path.isfile(p):
            src += read(p)

    # ---------- 1. 指南里引用的串口文案，必须逐字出现在源码里 ----------
    for s in COMMON_STRINGS + cfg["strings"]:
        check(s in src, "串口文案在源码里找不到：%r" % s)
        check(s in guide, "指南里没引用到这条文案：%r" % s)

    # ---------- 2. 串口命令字符，必须真的被识别 ----------
    for cmd in ("'z'", "'w'", "'t'", "'d'", "'h'"):
        check(cmd in src, "源码里没有处理串口命令 %s" % cmd)

    # ---------- 3. 引脚分配，必须与指南表格一致 ----------
    # 模式相关的引脚只看 config.h 里该模式真正生效的那一段
    cfg_src = read(os.path.join(SRC, "config.h"))
    branch = config_branch(cfg_src, parallel)
    check(branch != "", "config.h 里找不到 #if LCD_PARALLEL / #else 分支")
    for name, kexpr, addr in cfg["pins"]:
        pat = r"PIN\(\s*%s\s*,\s*%s\s*,\s*%s\s*\)" % (
            name, re.escape(kexpr), re.escape(addr))
        check(re.search(pat, branch) is not None,
              "引脚定义对不上（%s 模式）：%s 应为 %s / %s" % (mode, name, kexpr, addr))
        check(name in guide, "指南里没提到引脚 %s" % name)
    # 公共引脚（按键 / 蜂鸣器）在 #endif 外面，两种模式都一样
    for name, kexpr, addr in COMMON_PINS:
        pat = r"PIN\(\s*%s\s*,\s*%s\s*,\s*%s\s*\)" % (
            name, re.escape(kexpr), re.escape(addr))
        check(re.search(pat, cfg_src) is not None,
              "公共引脚定义对不上：%s 应为 %s / %s" % (name, kexpr, addr))
        check(name in guide, "指南里没提到引脚 %s" % name)

    # ---------- 4. 标定与滤波参数 ----------
    m = re.search(r"#define\s+CAL_WEIGHT_10G\s+(\d+)", src)
    check(m is not None, "找不到 CAL_WEIGHT_10G")
    if m:
        cal = int(m.group(1))
        check(cal == 2000, "CAL_WEIGHT_10G 应为 2000（200.0 g），实际 %d" % cal)
        check("200.0 g" in guide, "指南里没写标定砝码 200.0 g")

    m = re.search(r"#define\s+FILTER_LEN\s+(\d+)", src)
    check(m is not None, "找不到 FILTER_LEN")
    if m:
        fl = int(m.group(1))
        check(fl == 5, "FILTER_LEN 应为 5，实际 %d" % fl)
        check("FILTER_LEN" in guide, "指南里没提到 FILTER_LEN")

    m = re.search(r"#define\s+UART_TH1\s+(0x[0-9A-Fa-f]+)", src)
    check(m is not None, "找不到 UART_TH1")
    if m:
        th1 = m.group(1).lower()
        check(th1 == "0xfd", "UART_TH1 应为 0xFD，实际 %s" % th1)
        check("0xFD" in guide or "0xfd" in guide, "指南里没写 UART_TH1 = 0xFD")
        check("0xF5" in guide, "指南里没提 11.0592MHz 要改 0xF5")

    # ---------- 5. I2C 扫描范围（两种模式都要在 config.h 里） ----------
    lo = re.search(r"#define\s+I2C_SCAN_LOW\s+(0x[0-9A-Fa-f]+)", src)
    hi = re.search(r"#define\s+I2C_SCAN_HIGH\s+(0x[0-9A-Fa-f]+)", src)
    check(lo and hi, "找不到 I2C 扫描范围定义")
    if lo and hi:
        check(int(lo.group(1), 16) == 0x20, "I2C_SCAN_LOW 应为 0x20")
        check(int(hi.group(1), 16) == 0x3F, "I2C_SCAN_HIGH 应为 0x3F")
        check("0x20" in guide and "0x3F" in guide, "指南里没写 I2C 扫描范围 0x20–0x3F")

    # ---------- 6. 两版驱动接口必须一致 ----------
    drv_c = os.path.join(SRC, cfg["driver_c"])
    drv_h = os.path.join(SRC, cfg["driver_h"])
    check(os.path.isfile(drv_c), "找不到驱动源码：%s" % cfg["driver_c"])
    check(os.path.isfile(drv_h), "找不到驱动头文件：%s" % cfg["driver_h"])
    if os.path.isfile(drv_c):
        drv = read(drv_c)
        for api in DRIVER_API:
            check(api in drv, "%s 里缺少接口 %s" % (cfg["driver_c"], api))
    check(os.path.isfile(os.path.join(SRC, "lcd1602.h")),
          "找不到统一头文件 src/lcd1602.h")
    if os.path.isfile(os.path.join(SRC, "lcd1602.h")):
        uni = read(os.path.join(SRC, "lcd1602.h"))
        check("#if LCD_PARALLEL" in uni, "lcd1602.h 里没有按 LCD_PARALLEL 选择实现")
        check(cfg["driver_h"] in uni,
              "lcd1602.h 里没有包含本模式的驱动头 %s" % cfg["driver_h"])
    check("#include \"lcd1602.h\"" in src, "main.c 没有 include 统一头 lcd1602.h")

    # ---------- 7. HEX 产物：逐行校验 checksum + 记录 Flash 占用 ----------
    HEX = os.path.join(ROOT, "out", cfg["hex"])
    MEM = os.path.join(ROOT, "out", cfg["mem"])
    if not os.path.isfile(HEX):
        FAIL.append("找不到 HEX 产物：%s" % HEX)
    else:
        raw = read_bytes(HEX).decode("ascii", errors="replace")
        lines = [l.strip() for l in raw.splitlines() if l.strip()]
        check(len(lines) == cfg["hex_lines"],
              "%s 的 HEX 行数应为 %d，实际 %d" % (cfg["hex"], cfg["hex_lines"], len(lines)))
        check(str(cfg["hex_lines"]) in guide,
              "指南里没写 %s 的 HEX 行数 %d" % (cfg["hex"], cfg["hex_lines"]))
        lo_addr, hi_addr = 0xFFFF, 0
        for i, l in enumerate(lines, 1):
            if not l.startswith(":"):
                FAIL.append("%s 第 %d 行不是记录：%s" % (cfg["hex"], i, l[:40]))
                continue
            b = bytes.fromhex(l[1:])
            if len(b) != b[0] + 5:
                FAIL.append("%s 第 %d 行长度不符" % (cfg["hex"], i))
                continue
            if (sum(b) & 0xFF) != 0:
                FAIL.append("%s 第 %d 行 checksum 错误：%s" % (cfg["hex"], i, l[:40]))
                continue
            if b[3] == 0:
                a = (b[1] << 8) | b[2]
                lo_addr = min(lo_addr, a)
                hi_addr = max(hi_addr, a + b[0] - 1)
        size = hi_addr - lo_addr + 1
        check(size == cfg["flash_bytes"],
              "%s 的 Flash 占用应为 %d 字节，实际 %d" % (cfg["hex"], cfg["flash_bytes"], size))
        check(str(cfg["flash_bytes"]) in guide,
              "指南里没写 %s 的 Flash 占用 %d" % (cfg["hex"], cfg["flash_bytes"]))
        check(cfg["flash_last"].upper() in guide.upper(),
              "指南里没写 %s 的 Flash 末地址 %s" % (cfg["hex"], cfg["flash_last"]))

    # ---------- 8. .mem 里的 RAM 报告 ----------
    if not os.path.isfile(MEM):
        FAIL.append("找不到内存报告：%s" % MEM)
    else:
        mem = read(MEM)
        m = re.search(r"ROM/EPROM/FLASH\s+0x0000\s+0x([0-9a-f]+)\s+(\d+)\s+(\d+)", mem)
        check(m is not None, "%s 里找不到 ROM 占用行" % cfg["mem"])
        if m:
            addr = int(m.group(1), 16)
            size = int(m.group(2))
            total = int(m.group(3))
            check(addr == int(cfg["flash_last"], 16),
                  "%s 末地址应为 %s，实际 0x%04X" % (cfg["mem"], cfg["flash_last"], addr))
            check(size == cfg["flash_bytes"],
                  "%s 占用字节数应为 %d，实际 %d" % (cfg["mem"], cfg["flash_bytes"], size))
            check(total == 8192, "%s 总容量应为 8192，实际 %d" % (cfg["mem"], total))
        check("Stack starts at: %s" % cfg["stack_at"] in mem,
              "%s 栈起点应为 %s" % (cfg["mem"], cfg["stack_at"]))
        check("%s bytes available" % cfg["stack_bytes"] in mem,
              "%s 栈余量应为 %s 字节" % (cfg["mem"], cfg["stack_bytes"]))
        check(cfg["stack_bytes"] in guide,
              "指南里没写 %s 的栈余量 %s 字节" % (mode, cfg["stack_bytes"]))
        check("No spare internal RAM space left" in mem,
              "内存报告应显示内部 RAM 已用满")
        check("256" in guide, "指南里没写内部 RAM 256 字节")

    # ---------- 9. 关键警告：readme.txt 里被纠正的地方，指南必须都提到 ----------
    for key in ("VSS VDD SDA SCK", "E+", "A−", "P1.5", "P2.0", "0x27", "0x38"):
        check(key in guide, "指南缺少关键纠正点：%s" % key)

    # ---------- 10. 两种屏接法：并行版的专属事实 ----------
    if parallel:
        # 并行版必须走 4 位、锁住位选、保留 P0 低 5 位
        check("#define LCD_PAR_CTRL_KEEP    0x1F" in src,
              "并行版 LCD_PAR_CTRL_KEEP 应为 0x1F（保留 P0.0-P0.4）")
        check("#define LCD_PAR_DIGSEL" in src, "并行版缺少 LCD_PAR_DIGSEL 定义")
        m = re.search(r"#define\s+LCD_PAR_DIGSEL\s+(0x[0-9A-Fa-f]+)", src)
        if m:
            check(int(m.group(1), 16) == 0x0F,
                  "LCD_PAR_DIGSEL 默认应为 0x0F（一位都不选中），实际 %s" % m.group(1))
        drv = read(os.path.join(SRC, "lcd1602_parallel.c"))
        check("lcd_probe" in drv, "并行驱动里缺少位选极性自检 lcd_probe")
        check("lcd_write4" in drv, "并行驱动里缺少 4 位写函数 lcd_write4")
        check("(nib & 0x0F) << 4" in drv, "并行驱动的数据线没放在 D4-D7 上")
        check("lcd_digsel" in drv, "并行驱动里没有导出 lcd_digsel")
        # 回归护栏：完整指令必须走 lcd_cmd()（自动拆两个 nibble），
        # 直接 lcd_write4(0x28) 会被 &0x0F 掩掉高 nibble，屏永远对不齐。
        for cmd in ("lcd_cmd(0x28)", "lcd_cmd(0x08)", "lcd_cmd(0x01)",
                    "lcd_cmd(0x06)", "lcd_cmd(0x0C)"):
            check(cmd in drv, "并行驱动的初始化序列缺少 %s" % cmd)
        for bad in ("lcd_write4(0x28,", "lcd_write4(0x0C,", "lcd_write4(0x01,"):
            check(bad not in drv,
                  "并行驱动里出现 %s —— 完整指令必须用 lcd_cmd()" % bad)
        # 指南必须讲清楚并行接法
        for key in ("并行直插", "LCD_PAR_DIGSEL", "P3.2", "P3.7",
                    "4 位并行", "共阳", cfg["flash_last"], cfg["stack_bytes"] + " 字节"):
            check(key in guide, "指南里没写并行版的要点：%s" % key)

    # ---------- 汇总 ----------
    # 指南里写的"多少项全部通过"必须和实际一致 —— 新增检查时两处都要改。
    check(str(cfg["verify_count"]) in guide,
          "指南里没写本模式的校验项数 %d" % cfg["verify_count"])

    print("校验模式：%s" % ("并行直插版屏" if parallel else "I2C 版屏"))
    print("校验项通过：%d" % OK)
    if FAIL:
        print("失败项：%d" % len(FAIL))
        for f in FAIL:
            print("  ! " + f)
        return 1
    print("全部通过：指南里的断言与源码/产物完全一致。")
    return 0


if __name__ == "__main__":
    sys.exit(main())
