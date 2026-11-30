#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
51 电子秤 · 一键编译脚本

用法：
    python build.py              编译 I2C 版屏（默认，免费、无 2KB 限制）
    python build.py --parallel   编译并行直插版屏（零焊接，零杜邦线）
    python build.py --both       两种都编译
    python build.py --keil       用 Keil C51 编译（需要正式版 BL51）

产物：
    build/out/scale.hex           I2C 版
    build/out/scale_parallel.hex  并行直插版

工具链位置：
  · SDCC   默认找 F:\\sdcc\\bin，也可以设环境变量 SDCC_HOME，或直接放进 PATH
  · Keil   默认找 F:\\ai-projects\\C51\\BIN，改下面 C51BIN 即可
"""

import os
import shutil
import subprocess
import sys

C51BIN = r"F:\ai-projects\C51\BIN"
C51LIB = r"F:\ai-projects\C51\LIB"

ROOT = os.path.dirname(os.path.abspath(__file__))
PROJ = os.path.dirname(ROOT)
SRC = os.path.join(PROJ, "src")
OUT = os.path.join(ROOT, "out")

# 两种屏接法各自的源文件清单
SOURCES = {
    "i2c":      ["main.c", "hx711.c", "lcd1602_i2c.c", "uart.c"],
    "parallel": ["main.c", "hx711.c", "lcd1602_parallel.c", "uart.c"],
}

# 产物文件名 + 给人看的名字
OUTNAME = {
    "i2c":      "scale.hex",
    "parallel": "scale_parallel.hex",
}
MEMNAME = {
    "i2c":      "scale_i2c.mem",
    "parallel": "scale_parallel.mem",
}
MODENAME = {
    "i2c":      "I2C 版屏",
    "parallel": "并行直插版屏",
}

# STC89C52RC: 8KB Flash, 512B RAM
CODE_SIZE = 8192

SDCC_CANDIDATES = [
    os.environ.get("SDCC_HOME", ""),
    r"F:\sdcc",
    r"C:\sdcc",
    r"C:\Program Files\SDCC",
]

# 屏接法旋钮文件（Keil 和 SDCC 都靠它，不用 -D）
MODE_HEADER = """/* ================================================================
 *  屏接法开关（本文件由 build/build.py 自动改写，手改会被覆盖）
 *
 *    0 = I2C 版       屏背面焊 PCF8574 转接板，走 P2.6=SDA / P2.7=SCL
 *                     优点：不影响数码管。缺点：要焊排针 + 接 4 根杜邦线。
 *
 *    1 = 并行直插版   屏左边那排 16 针公排针直接插开发板正面 "LCD1602"
 *                     的 16 针排母，零焊接零杜邦线。
 *                     代价：数码管不能和屏同时用（板子丝印原话："因引脚
 *                     共用，数码管显示和液晶屏不能同时使用"）；
 *                     HX711 搬到 P3.2 / P3.7。
 *
 *  切换办法：
 *     python build.py --parallel    （并行直插版）
 *     python build.py               （回到 I2C 版）
 *  用 Keil C51 手动编译时，直接改下面这一行的 0 / 1。
 * ================================================================ */
#define LCD_PARALLEL %d
"""


def set_lcd_mode(mode):
    """把 src/lcd_mode.h 里的旋钮改成当前模式。"""
    path = os.path.join(SRC, "lcd_mode.h")
    want = 1 if mode == "parallel" else 0
    text = MODE_HEADER % want
    old = None
    if os.path.isfile(path):
        with open(path, "r", encoding="utf-8") as f:
            old = f.read()
    if old != text:
        with open(path, "w", encoding="utf-8", newline="\n") as f:
            f.write(text)
    return want


def find_sdcc():
    """返回 sdcc.exe 所在目录，找不到返回 None"""
    for c in SDCC_CANDIDATES:
        if not c:
            continue
        exe = os.path.join(c, "bin", "sdcc.exe")
        if os.path.isfile(exe):
            return os.path.join(c, "bin")
    from shutil import which
    exe = which("sdcc")
    return os.path.dirname(exe) if exe else None


def run(args, cwd, env=None, show=None):
    e = dict(os.environ)
    if env:
        e.update(env)
    proc = subprocess.run(
        args, cwd=cwd, env=e,
        stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
        universal_newlines=True, errors="replace",
    )
    out = proc.stdout or ""
    for line in out.splitlines():
        s = line.strip()
        if not s:
            continue
        if show is None:
            if ("error" in s.lower()) or ("warning" in s.lower()):
                print("      | " + s)
        elif show(s):
            print("      | " + s)
    return proc.returncode, out


# ---------------------------------------------------------------- SDCC

def build_sdcc(mode):
    sdcc_bin = find_sdcc()
    if not sdcc_bin:
        print("[错误] 找不到 SDCC。")
        print("       装一个：https://sourceforge.net/projects/sdcc/files/sdcc-win64/")
        print("       装完设环境变量 SDCC_HOME=<安装目录>，或把它的 bin 加进 PATH。")
        return 1

    sdcc = os.path.join(sdcc_bin, "sdcc.exe")
    packihx = os.path.join(sdcc_bin, "packihx.exe")
    print("SDCC   : %s" % sdcc)

    # SDCC 的 sdcpp 会去调 cc1，Windows 上必须有 cc1.exe（官方包只给了无扩展名的 cc1）
    cc1 = os.path.join(sdcc_bin, "cc1")
    cc1exe = os.path.join(sdcc_bin, "cc1.exe")
    if os.path.isfile(cc1) and not os.path.isfile(cc1exe):
        shutil.copyfile(cc1, cc1exe)
        print("        （已自动补上 cc1.exe）")

    # sdcpp 靠 PATH 找 cc1，所以要把 sdcc 的 bin 放进 PATH
    env = {"PATH": sdcc_bin + os.pathsep + os.environ.get("PATH", "")}

    if not os.path.isdir(OUT):
        os.makedirs(OUT)

    common = ["-mmcs51", "--model-small",
              "--code-loc", "0x0000", "--code-size", str(CODE_SIZE)]

    sources = SOURCES[mode]

    print("\n[1] 编译源码")
    for name in sources:
        src = os.path.join(SRC, name)
        print("  -> %s" % name)
        rc, _ = run([sdcc] + common + ["-c", src], SRC, env)
        if rc != 0:
            print("[失败] %s 编译未通过" % name)
            return 1

    print("\n[2] 链接")
    rels = [os.path.join(SRC, os.path.splitext(n)[0] + ".rel") for n in sources]
    ihx = os.path.join(OUT, "scale.ihx")
    rc, _ = run([sdcc] + common + ["--out-fmt-ihx"] + rels + ["-o", ihx], SRC, env)
    if rc != 0:
        print("[失败] 链接未通过")
        return 1

    print("\n[3] 生成 Intel HEX")
    # packihx 把结果打到 stdout，自己收过来写成 .hex
    # 注意：packihx 结尾还会打一行 "packihx: read N lines, wrote M: OK."，
    #       这一行不是 hex 记录，写进文件会污染 STC-ISP，所以要过滤掉。
    proc = subprocess.run([packihx, ihx], cwd=OUT, env=env,
                          stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                          universal_newlines=True, errors="replace")
    text = proc.stdout or ""
    records = [ln.strip() for ln in text.splitlines()
               if ln.strip().startswith(":")]
    notes = [ln.strip() for ln in text.splitlines()
             if ln.strip() and not ln.strip().startswith(":")]
    for n in notes:
        print("      | " + n)
    hex_path = os.path.join(OUT, OUTNAME[mode])
    with open(hex_path, "w") as f:
        f.write("\n".join(records) + "\n")
    if proc.returncode != 0:
        print("[失败] packihx 失败")
        print(text)
        return 1
    if not records:
        print("[失败] packihx 没有产生任何 hex 记录")
        return 1

    # 内存报告按模式各留一份（SDCC 每次链接都会覆盖 scale.mem）
    mem_src = os.path.join(OUT, "scale.mem")
    if os.path.isfile(mem_src):
        shutil.copyfile(mem_src, os.path.join(OUT, MEMNAME[mode]))

    return report(hex_path, "SDCC / %s" % MODENAME[mode])


# ---------------------------------------------------------------- Keil

def build_keil(mode):
    exe = os.path.join(C51BIN, "C51.EXE")
    if not os.path.isfile(exe):
        print("[错误] 找不到 C51 编译器：%s" % exe)
        print("       请修改本脚本顶部的 C51BIN。")
        return 1

    print("Keil   : %s" % exe)
    if not os.path.isdir(OUT):
        os.makedirs(OUT)

    env = {"C51LIB": C51LIB,
           "C51INC": os.path.join(os.path.dirname(C51LIB), "INC")}

    sources = SOURCES[mode]

    print("\n[1] 编译源码")
    for name in sources:
        src = os.path.join(SRC, name)
        print("  -> %s" % name)
        rc, _ = run([exe, src], SRC, env,
                     show=lambda s: "ERROR" in s or "WARNING" in s or "COMPLETION" in s)
        if rc != 0:
            print("[失败] %s 编译未通过" % name)
            return 1

    print("\n[2] 汇编 STARTUP.A51")
    startup = os.path.join(OUT, "STARTUP.A51")
    if not os.path.isfile(startup):
        shutil.copyfile(os.path.join(C51LIB, "STARTUP.A51"), startup)
    rc, _ = run([os.path.join(C51BIN, "A51.EXE"), "STARTUP.A51"], OUT, env)
    if rc != 0:
        print("[失败] STARTUP.A51 汇编未通过")
        return 1

    print("\n[3] 链接")
    objs = ",".join([os.path.join(SRC, os.path.splitext(n)[0] + ".OBJ") for n in sources])
    rc, out = run([os.path.join(C51BIN, "BL51.EXE"),
                   objs + ",STARTUP.OBJ", "TO", "scale.ABS"], OUT, env)
    for line in out.splitlines():
        s = line.strip()
        if "Program Size" in s or "RESTRICTED" in s or "ERROR" in s:
            print("      | " + s)
    if "RESTRICTED VERSION" in out:
        print()
        print("      >>> BL51 是评估版（SN: Eval Version），链接器限制 2KB 代码。")
        print("      >>> 本工程约 5.5KB，评估版链不过，这是正常的，不是代码错了。")
        print("      >>> 用正式版 Keil，或者直接用 SDCC：python build.py")
        return 2

    print("\n[4] 生成 Intel HEX")
    rc, _ = run([os.path.join(C51BIN, "OH51.EXE"), "scale.ABS"], OUT, env)
    if rc != 0:
        print("[失败] 生成 hex 失败")
        return 1

    hex_path = os.path.join(OUT, OUTNAME[mode])
    shutil.copyfile(os.path.join(OUT, "scale.hex"), hex_path)
    return report(hex_path, "Keil C51 / %s" % MODENAME[mode])


# ---------------------------------------------------------------- 汇总

def report(hex_path, who):
    size = os.path.getsize(hex_path) if os.path.isfile(hex_path) else 0

    # 统计实际占用的 flash 字节数 + 校验每行 checksum
    lo, hi, bad, lines = 0xFFFF, 0, 0, 0
    problems = []
    with open(hex_path) as f:
        for line in f:
            line = line.strip()
            if not line:
                continue
            lines += 1
            if not line.startswith(":"):
                bad += 1
                problems.append("第 %d 行不是 hex 记录：%s" % (lines, line[:40]))
                continue
            b = bytes.fromhex(line[1:])
            if len(b) != b[0] + 5:
                bad += 1
                problems.append("第 %d 行长度不符：声明 %d 字节，实际 %d 字节"
                                % (lines, b[0], len(b) - 5))
                continue
            if (sum(b) & 0xFF) != 0:
                bad += 1
                problems.append("第 %d 行 checksum 错误：%s" % (lines, line[:40]))
                continue
            if b[3] == 0:
                addr = (b[1] << 8) | b[2]
                lo = min(lo, addr)
                hi = max(hi, addr + b[0] - 1)

    print("\n" + "=" * 64)
    print("编译成功（%s）" % who)
    print("    hex       : %s" % hex_path)
    print("    文件大小  : %d 字节（文本）" % size)
    print("    hex 行数  : %d" % lines)
    print("    校验和    : %s" % ("全部通过" if bad == 0 else "%d 行有问题" % bad))
    for p in problems[:10]:
        print("      ! " + p)
    if hi >= lo:
        print("    flash 占用: 0x%04X - 0x%04X = %d 字节 / %d 字节"
              % (lo, hi, hi - lo + 1, CODE_SIZE))
    print("-" * 64)
    print("烧录：STC-ISP -> 芯片选 STC89C52RC -> 载入上面的 hex")
    print("      -> 点\"下载/编程\" -> 给开发板断电再上电（冷启动）")
    print("=" * 64)
    return 0 if bad == 0 else 1


def run_verify(mode):
    """跑一致性校验：把指南里的断言拿回源码和产物里核对。"""
    script = os.path.join(ROOT, "verify.py")
    if not os.path.isfile(script):
        return 0
    print("\n[4] 一致性校验（指南 vs 源码 vs 产物）")
    args = [sys.executable, script]
    if mode == "parallel":
        args.append("--parallel")
    proc = subprocess.run(args, cwd=ROOT,
                          stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                          universal_newlines=True, errors="replace")
    for line in (proc.stdout or "").splitlines():
        print("      | " + line)
    return proc.returncode


def build_one(mode, use_keil):
    print("\n" + "#" * 64)
    print("# 屏接法：%s   (LCD_PARALLEL = %d)"
          % (MODENAME[mode], 1 if mode == "parallel" else 0))
    print("#" * 64)
    set_lcd_mode(mode)
    if use_keil:
        rc = build_keil(mode)
    else:
        rc = build_sdcc(mode)
    if rc != 0:
        return rc
    vrc = run_verify(mode)
    if vrc != 0:
        print()
        print(">>> 编译成功，但一致性校验未通过，请按上面的 ! 逐条修。")
        return 1
    return 0


def main():
    args = sys.argv[1:]
    use_keil = "--keil" in args

    if "--parallel" in args:
        modes = ["parallel"]
    elif "--i2c" in args:
        modes = ["i2c"]
    elif "--both" in args:
        modes = ["i2c", "parallel"]
    else:
        modes = ["i2c"]

    print("工作目录：%s" % ROOT)
    rc = 0
    for mode in modes:
        r = build_one(mode, use_keil)
        if r != 0:
            rc = r
    return rc


if __name__ == "__main__":
    sys.exit(main())
