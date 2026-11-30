#ifndef CONFIG_H
#define CONFIG_H

/* ================================================================
 *  电子秤课程设计 · 全局配置
 *  目标板：路狼 C 型 51 学习板（批次 JLC2025-04，STC89C52RC）
 *  依据：开发板背面丝印 b2e1b27a2b6f0173cd5600cc142c099e.jpg
 *
 *  本工程的源码同时兼容两套 8051 编译器：
 *    · Keil C51   （BL51 链接器是正式版时用）
 *    · SDCC 4.6   （免费无限制，本机实测出 hex 用它）
 *  差别只有下面这几个宏，两边编译的是同一份代码。
 * ================================================================ */

#ifdef __SDCC
  #include <mcs51/8052.h>
  #define CODE            __code
  #define IDATA           __idata
  #define NOP()           __asm nop __endasm;
  /* nm = 变量名, kexpr = Keil 写法(P2^4), addr = SDCC 位地址 */
  #define PIN(nm, kexpr, addr)   __sbit __at addr nm
#else
  #include <REG52.H>
  #include <INTRINS.H>
  #define CODE            code
  #define IDATA           idata
  #define NOP()           _nop_();
  #define PIN(nm, kexpr, addr)   sbit nm = kexpr
#endif

/* ---------------- 引脚分配（全部依据开发板背面丝印）----------------
 *  P0.0-P0.7  数码管段码 a-dp（板上串 100Ω 电阻排 R24-R31）→ 不占用
 *  P1.0-P1.7  灯 D1-D8（各带 1k 串联电阻）→ 不占用（带载时高电平不可靠）
 *  P2.0-P2.3  数码管位选                              → 不占用
 *  P2.4-P2.7  LCD1602 并行插座 D4-D7（插座空着时完全空闲）→ 用在这里
 *  P3.0/P3.1  板载 USB 串口（CH340）                  → 调试输出
 *  P3.2       红外接收头                              → 不占用
 *  P3.3/P3.4/P3.5  K5/K4/K3 独立按键                   → 标定/去皮
 *  P3.6       蜂鸣器（无源）                          → 提示音
 *  P3.7       DS18B20                                 → 不占用
 * --------------------------------------------------------- */

/* ================= 屏接法开关（两种都能用）======================
 *  LCD_PARALLEL = 0  →  I2C 版（默认）
 *      把屏底部 VSS/VDD/SDA/SCK 四个空焊盘焊上 4 针排针，
 *      分别接 P2.6(SDA) / P2.7(SCL) / GND / +5V。
 *      优点：不影响数码管；缺点：要焊 4 针排针 + 接 4 根线。
 *
 *  LCD_PARALLEL = 1  →  并行直插版
 *      屏左边那排 16 针公排针直接插开发板正面的 "LCD1602" 16 针排母，
 *      零焊接零杜邦线。
 *      代价：并行口占掉 P2.0-P2.7(数据) + P0.5(EN) P0.6(RW) P0.7(RS)，
 *            数码管会乱亮（板子丝印原话："因引脚共用，数码管显示和液晶屏
 *            不能同时使用"）；HX711 只好搬到 P3.2 / P3.7。
 *
 *  build.py --parallel 会自动把 src/lcd_mode.h 里的旋钮改成 1；
 *  用 Keil C51 编译时请手动把那个文件里的 0 改成 1。
 * ============================================================ */
#ifndef LCD_PARALLEL
  #include "lcd_mode.h"     /* 屏接法旋钮，build.py 自动改写 */
#endif

#if LCD_PARALLEL

  /* 并行直插版：开发板丝印 "LCD1602: D0-D7 对应 P2.0-P2.7，E-P0.5，RW-P0.6，RS-P0.7"
     数据线用整口 P2 一次输出，EN/RW/RS 走 P0 的高 3 位（低 5 位是数码管段码，别动） */
  #define LCD_PAR_DATA_PORT   P2      /* D0-D7 整口 */
  #define LCD_PAR_EN_MASK      0x20   /* P0.5 = EN */
  #define LCD_PAR_RW_MASK      0x40   /* P0.6 = RW */
  #define LCD_PAR_RS_MASK      0x80   /* P0.7 = RS */
  #define LCD_PAR_CTRL_KEEP    0x1F   /* 保留 P0.0-P0.4（数码管段码 a-e），一个位都不动 */

  /* P2.0-P2.3 是数码管位选。驱动只走 4 位并行（D4-D7 = P2.4-P2.7），
     P2.0-P2.3 就空出来了 —— 这里给它一个"一位都不选中"的值，
     数码管就不会亮，P0.5/P0.6/P0.7 也不会被数码管的段码拉低，
     LCD 的 EN/RW/RS 才能稳稳拉到有效高电平。

     本板是**共阳**数码管（readme 第 9 行），位选低有效：
       0x0F = 全不选中（默认，对的）
       0x00 = 全选中（万一你的板子是共阴/高有效才用这个）
     程序上电会自己探测（见 lcd1602_parallel.c 的 lcd_probe），
     探不到就退回这里的默认值，所以一般不用手改。 */
  #define LCD_PAR_DIGSEL       0x0F

  /* HX711 搬到 P3.2 / P3.7：
     P3.7 原是 DS18B20 插座，**用并行版请把 DS18B20 拔掉**（否则总线上有干扰）；
     P3.2 原是红外接收头插座，插着也不影响 SCK 输出，可留。 */
  PIN(HX711_SCK, P3^2, 0xB2);
  PIN(HX711_DT,  P3^7, 0xB7);

#else

  /* I2C 版（默认） */
  /* HX711：SCK 是单片机输出，DT 是 HX711 输出 */
  PIN(HX711_SCK, P2^4, 0xA4);
  PIN(HX711_DT,  P2^5, 0xA5);

  /* I2C（PCF8574 转接板） */
  PIN(LCD_SDA,   P2^6, 0xA6);
  PIN(LCD_SCL,   P2^7, 0xA7);

#endif

/* 板载独立按键：按下接地，松开为高 */
PIN(KEY_TARE,  P3^5, 0xB5);   /* K3：去皮 */
PIN(KEY_CAL,   P3^4, 0xB4);   /* K4：标定 */
PIN(KEY_DEBUG, P3^3, 0xB3);   /* K5：调试模式 */

/* 蜂鸣器（无源，必须给方波才会响） */
PIN(BUZZER,    P3^6, 0xB6);

/* ---------------- 串口 ---------------- */
/* 晶振 12MHz 时 9600 波特对应 TH1=0xFD；
   若板上晶振是 11.0592MHz，请改成 0xF5 后重新编译。 */
#define UART_TH1   0xFD
#define UART_BAUD  9600

/* ---------------- 标定参数 ----------------
 * CAL_WEIGHT_10G：标定砝码重量，单位 0.1 克。
 *   2000 = 200.0 克。换成 500g 就写 5000。 */
#define CAL_WEIGHT_10G   2000

/* 中值滤波窗口长度 */
#define FILTER_LEN        5

/* LCD 背光：PCF8574 的 P3 接背光三极管 */
#define LCD_BACKLIGHT_ON  1

/* I2C 地址扫描范围（PCF8574=0x27，PCF8574A=0x38，地址位全 1 时 0x2F/0x3F） */
#define I2C_SCAN_LOW      0x20
#define I2C_SCAN_HIGH     0x3F

#endif /* CONFIG_H */
