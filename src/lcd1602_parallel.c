#include "config.h"
#include "lcd1602_parallel.h"
#include "uart.h"

/* ================================================================
 *  LCD1602A 4 位并行驱动（零焊接直插版）
 *
 *  接线依据（开发板背面丝印原文）：
 *      LCD1602：D0-D7 对应 P2.0-P2.7，E-P0.5，RW-P0.6，RS-P0.7
 *
 *  为什么用 4 位而不是 8 位 —— 这是这块板子上最关键的一个决定：
 *
 *  本板是**共阳数码管**（readme.txt 第 9 行），位选是 P2.0-P2.3，低有效。
 *  数码管的段码线 P0.0-P0.7 各串了 1kΩ（板上标着 102）接到段引脚，
 *  段引脚是共阳数码管的**阴极**。
 *
 *  算一笔账：一旦某一位数码管被选中，它的公共阳极就是 +5V，
 *  于是有一条电流回路：+5V → 段内 LED → 1kΩ → P0.x → 单片机内部弱上拉 → +5V。
 *  这条回路会把 P0.x 拉到大约 1.7V，而 LCD 的 EN/RW/RS 需要 ≥3.5V 才算高电平。
 *
 *  如果走 8 位并行，P2.0-P2.3 会装满 LCD 的 ASCII 数据（0x20~0x7F），
 *  低 4 位乱跳 → 数码管被随机选中 → EN/RS 被压到 1.7V → **屏永远不亮**。
 *
 *  走 4 位并行只用 D4-D7（P2.4-P2.7），把 P2.0-P2.3 锁成"一位都不选中"，
 *  数码管就彻底不亮，P0.5/P0.6/P0.7 没有负载，
 *  靠单片机内部弱上拉就能拉到 4.8V —— 屏正常显示。
 *
 *  另外三个电气坑：
 *
 *  坑 1：P0 是开漏口。写 1 只是"接上一个内部弱上拉"，不是强驱动高电平。
 *       LCD 的 EN / RS 是 CMOS 输入（不吃电流），弱上拉能把稳态拉到
 *       4.8V 左右，稳态电平是够的；但从 0 爬到 VIH(≈3.5V) 需要几微秒。
 *       所以本驱动：
 *         · RS 做成"粘滞"的 —— 只有真的要变的时候才动引脚，
 *           连着发 16 个字符只付一次上升沿的等待；
 *         · 每次改完 RS / 数据线，都延时等电平稳住，再打 E 脉冲。
 *
 *  坑 2：不读忙标志（BF）。
 *       读 BF 要把 RW 拉高再读 P0，而 P0 是开漏口，一拉高就变成弱上拉，
 *       读回来的可能是自己的弱上拉而不是屏内部状态。改用固定延时，更稳。
 *
 *  坑 3：位选极性靠软件自检，不靠猜。
 *       lcd_probe() 会把 EN 松手（写 1），等 200us，再读回 P0.5 的引脚电平：
 *       能被内部弱上拉拉到高 = 当前位选值没选中任何一位 = 对的。
 *       探不到就换另一种极性再试一遍。
 * ================================================================ */

/* 电平稳定等待（微秒）。
   写 1 后靠内部弱上拉爬升，20us 对 12MHz 的 8051 是相当保守的余量。 */
#define LCD_PAR_SETTLE   20

/* 普通指令 / 数据的执行时间（微秒）。
   HD44780 绝大多数指令 <= 37us，取 50us 保险。 */
#define LCD_PAR_EXEC     50

unsigned char lcd_addr    = 0;      /* 并行版没有 I2C 地址，恒为 0 */
unsigned char lcd_present = 0;

/* 自检出来的位选值（写到 P2.0-P2.3），串口会打出来，方便排查 */
unsigned char lcd_digsel  = 0x0F;    /* P2.0-P2.3 = 数码管位选 */

/* P0 / P2 的影子寄存器。
   为什么不用"读回引脚电平"来判断是否需要重新写？
   因为弱上拉还没把电平拉到位时，读回来的就是 0，
   会把刚写上去的高位自己抹掉。自己记着写了什么最保险。 */
static unsigned char p0_shadow = 0x1F;    /* 低 5 位 = 复位值(1)，一个位都不动 */
static unsigned char p2_shadow = 0xFF;    /* 复位后 P2 就是 0xFF */
static unsigned char rs_state  = 0xFF;    /* 0xFF = 还没设置过 RS */

/* 打一个 E 脉冲：拉高 >= 450ns 再拉低，下降沿锁存数据 */
static void lcd_pulse(void)
{
    P0 = (unsigned char)(p0_shadow | LCD_PAR_EN_MASK);
    delay_us(2);
    P0 = p0_shadow;
}

/* 写 4 位（放在 D4-D7 = P2.4-P2.7）。rs: 0 = 命令, 1 = 数据 */
static void lcd_write4(unsigned char nib, unsigned char rs)
{
    unsigned char v = (unsigned char)(lcd_digsel | ((nib & 0x0F) << 4));

    if (rs != rs_state) {
        /* 只改 RS 这一位，低 5 位（数码管段码）原样保留 */
        p0_shadow = (unsigned char)((p0_shadow & LCD_PAR_CTRL_KEEP) |
                                    (rs ? LCD_PAR_RS_MASK : 0x00));
        P0 = p0_shadow;
        rs_state = rs;
        delay_us(LCD_PAR_SETTLE);      /* 等 RS 电平爬到位 */
    }

    if (v != p2_shadow) {
        p2_shadow = v;
        LCD_PAR_DATA_PORT = v;         /* P2 整口输出，低 4 位保持位选值 */
        delay_us(LCD_PAR_SETTLE);      /* 等 D4-D7 爬到位 */
    }

    lcd_pulse();
    delay_us(LCD_PAR_EXEC);            /* 等屏把这条指令执行完 */
}

static void lcd_cmd(unsigned char c)
{
    lcd_write4((unsigned char)(c >> 4), 0);
    lcd_write4((unsigned char)(c & 0x0F), 0);
}

static void lcd_data(unsigned char c)
{
    lcd_write4((unsigned char)(c >> 4), 1);
    lcd_write4((unsigned char)(c & 0x0F), 1);
}

/* ---------------- 位选极性自检 ----------------
 * 把 EN 松手（写 1），等弱上拉把 P0.5 拉起来，再读回引脚电平。
 *   读回 1 = P0.5 是干净的（没被数码管段码拖住）→ 当前位选值可用
 *   读回 0 = 有数码管位被选中了 → 得换一种位选极性
 * 探测期间 RW=0（写模式）、RS=0（命令模式）、数据线全 0，
 * 所以 LCD 最多收到一条无害的"功能设置"指令。 */
static unsigned char lcd_probe(void)
{
    unsigned char r;

    LCD_PAR_DATA_PORT = lcd_digsel;        /* 数据线全 0 */
    p2_shadow = lcd_digsel;

    /* EN 松手拉高，RW/RS 保持低（写模式 / 命令模式） */
    p0_shadow = (unsigned char)(LCD_PAR_CTRL_KEEP | LCD_PAR_EN_MASK);
    P0 = p0_shadow;
    delay_us(200);                     /* 给弱上拉 200us 充电时间 */

    r = (unsigned char)((P0 & LCD_PAR_EN_MASK) ? 1 : 0);

    P0 = LCD_PAR_CTRL_KEEP;            /* 全部松开，EN 落回低 */
    p0_shadow = LCD_PAR_CTRL_KEEP;
    rs_state = 0x00;
    delay_us(20);
    return r;
}

/* ---------------- 对外接口 ---------------- */

void lcd_scan(void)
{
    /* 并行版没有 I2C 总线，没什么可扫的。 */
    lcd_addr = 0;
}

unsigned char lcd_init(void)
{
    unsigned char ok;

    /* 上电先把 E / RW / RS 全拉低，避免刚上电就乱闪一屏 */
    p0_shadow = LCD_PAR_CTRL_KEEP;
    P0 = p0_shadow;
    rs_state = 0x00;
    p2_shadow = 0xFF;
    lcd_digsel = LCD_PAR_DIGSEL;

    delay_ms(20);                 /* 上电稳定，HD44780 要求 >= 15ms */

    /* --- 位选极性自检 --- */
    ok = lcd_probe();
    if (!ok) {
        lcd_digsel = (unsigned char)((~LCD_PAR_DIGSEL) & 0x0F);
        if (!lcd_probe()) {
            lcd_digsel = LCD_PAR_DIGSEL;   /* 两种都不行，退回默认值 */
        }
    }

    /* --- 4 位模式初始化序列 ---
       先用 D4-D7 连发三次 0x3（等价于 8 位模式的 0x30，DL=1），
       再发 0x2（DL=0）切进 4 位模式，然后正式配置。

       注意：lcd_write4() 只发"一个 nibble"，
       所以凡是完整指令（0x28 / 0x08 / 0x01 / 0x06 / 0x0C）
       都必须走 lcd_cmd()，它会自动拆成高 nibble + 低 nibble 两次发。
       直接拿 lcd_write4 去发 0x28 会被 &0x0F 掩成 0x8，屏就永远对不齐。 */
    lcd_write4(0x03, 0);  delay_ms(5);
    lcd_write4(0x03, 0);  delay_ms(1);
    lcd_write4(0x03, 0);  delay_ms(1);
    lcd_write4(0x02, 0);  delay_ms(1);

    lcd_cmd(0x28);           /* 4 位 / 2 行 / 5x8 点阵 */
    lcd_cmd(0x08);           /* 显示关闭 */
    lcd_cmd(0x01);           /* 清屏 */
    delay_ms(3);             /* 清屏要 1.52ms 以上 */
    lcd_cmd(0x06);           /* 光标右移，画面不移动 */
    lcd_cmd(0x0C);           /* 开显示，不显示光标 */

    lcd_present = 1;
    return 1;
}

void lcd_clear(void)
{
    lcd_cmd(0x01);
    delay_ms(3);
}

void lcd_goto(unsigned char row, unsigned char col)
{
    lcd_cmd((unsigned char)((row == 0 ? 0x00 : 0x40) + col));
}

void lcd_putc_(char c)
{
    lcd_data((unsigned char)c);
}

void lcd_puts(const char CODE *s)
{
    while (*s) {
        lcd_data((unsigned char)*s++);
    }
}

void lcd_write_at(unsigned char row, unsigned char col, const char CODE *s)
{
    lcd_goto(row, col);
    lcd_puts(s);
}

void lcd_backlight(unsigned char on)
{
    /* 并行直插时屏的背光由模块自己的电路决定（多数模块常亮），
       程序不去控制它。这里留个空函数是为了和 I2C 版接口一致。 */
    (void)on;
}

/* ---------------- 24C02 EEPROM ----------------
   并行版把 P2.4-P2.7 让给了屏幕的 D4-D7，板上没有另一条 I2C 总线，
   24C02 够不着。这两个函数固定返回 0，main.c 会自动把标定值
   降级成"只存在 RAM 里"，主功能不受影响。 */

unsigned char eeprom_read(unsigned char addr, unsigned char *buf, unsigned char len)
{
    (void)addr; (void)buf; (void)len;
    return 0;
}

unsigned char eeprom_write(unsigned char addr, unsigned char *buf, unsigned char len)
{
    (void)addr; (void)buf; (void)len;
    return 0;
}
