#include "config.h"
#include "uart.h"
#include "hx711.h"
#include "lcd1602.h"

/* ================================================================
 *  51 电子秤 主程序
 *  STC89C52RC + HX711(HW-031) + LCD1602A + 称重传感器
 *
 *  屏幕接法两种，靠 config.h 里的 LCD_PARALLEL 切（编译时决定）：
 *      LCD_PARALLEL = 0  I2C 版（PCF8574 转接板），默认
 *      LCD_PARALLEL = 1  并行直插版（屏插开发板 "LCD1602" 排母，零焊接）
 *  两版的对外接口完全一样，这个文件不用改。
 *
 *  按键（板载独立按键，按下接地）
 *      K3 (P3.5) = 去皮 / 标定时记录零点
 *      K4 (P3.4) = 进入标定 / 标定时记录跨度
 *      K5 (P3.3) = 调试模式开关 / 取消标定
 *
 *  串口命令（板载 CH340，9600 8N1）
 *      z = 记录零点    w = 记录跨度（用 CAL_WEIGHT_10G）
 *      t = 去皮        d = 调试模式      h = 帮助
 *
 *  换算全部用整数定点，不用 float：
 *  8051 上 float 库要吃掉 1.5KB 代码和一坨堆栈，不值当。
 *  做法是把标定结果存成"每 0.1 克对应多少 AD 计数 ×256"，
 *  换算时 (AD差 × 256) / 该值，24 位 AD 值最大也不会溢出 32 位。
 *
 *  注意：函数参数尽量少、尽量别用指针。
 *  SDCC 默认把第 2 个及以后的参数放进静态参数区（占内部 RAM），
 *  指针参数还要占 3 字节，堆起来能把 256 字节内部 RAM 撑爆。
 * ================================================================ */

#define ST_NORMAL   0
#define ST_CAL_ZERO 1
#define ST_CAL_SPAN 2

#define EE_MAGIC0   0xC5
#define EE_MAGIC1   0x5C

/* 状态标志位 */
#define F_CAL     0x01      /* 已标定 */
#define F_DEBUG   0x02      /* 调试模式 */
#define F_PREV_T  0x04      /* 去皮键上一次是高 */
#define F_PREV_C  0x08      /* 标定键上一次是高 */
#define F_PREV_D  0x10      /* 调试键上一次是高 */

static const char CODE HEXD[] = "0123456789ABCDEF";

/* ---------------- 全局状态 ---------------- */
static unsigned char state = ST_NORMAL;
static unsigned char flags = 0;

static long raw_ad = 0;
static long filtered_ad = 0;
static long ad_zero = 0;
static long ad_span = 0;
static long tare10 = 0;             /* 皮重，单位 0.1 克 */

/* 每 0.1 克对应多少 AD 计数 ×256（标定得到） */
static unsigned long counts_q8 = 1;

/* LCD 行缓冲 + 数字/EEPROM 暂存（static 避免反复占栈） */
static char IDATA lcd_buf[17];
static char IDATA num_buf[12];
static unsigned char IDATA ee_buf[16];

/* ---------------- 数字转字符串 ----------------
 * 结果一律写进 num_buf，函数不再传指针（省 SDCC 的参数区）。
 * dec = 小数位数（0 或 1）。返回字符个数。 */
static unsigned char fmt_num(long v, unsigned char dec)
{
    unsigned char n = 0, i, len = 0;
    char t[12];
    long a = (v < 0) ? -v : v;

    if (v < 0) num_buf[len++] = '-';

    if (a == 0) {
        t[n++] = '0';
    } else {
        while (a > 0 && n < 11) {
            t[n++] = (char)('0' + (unsigned char)(a % 10));
            a /= 10;
        }
    }
    if (dec == 0) {
        for (i = n; i > 0; i--) {
            num_buf[len++] = t[i - 1];
        }
    } else if (n == 1) {
        num_buf[len++] = t[0];
        num_buf[len++] = '.';
        num_buf[len++] = '0';
    } else {
        for (i = n; i > 0; i--) {
            if (i == 1) num_buf[len++] = '.';
            num_buf[len++] = t[i - 1];
        }
    }
    num_buf[len] = 0;
    return len;
}

/* ---------------- LCD 画线工具 ---------------- */

static unsigned char bl;

static void bput(char c)
{
    if (bl < 16) lcd_buf[bl++] = c;
}

static void bputs(const char CODE *s)
{
    while (*s && bl < 16) {
        bput(*s++);
    }
}

/* 把 num_buf 里的内容右对齐写到当前行（宽度 width），前面补空格 */
static void bput_right(unsigned char len, unsigned char width)
{
    unsigned char i;
    for (i = len; i < width && bl < 16; i++) {
        bput(' ');
    }
    for (i = 0; i < len && bl < 16; i++) {
        bput(num_buf[i]);
    }
}

static void lcd_show_line(unsigned char row)
{
    unsigned char i;
    lcd_goto(row, 0);
    for (i = 0; i < 16; i++) {
        lcd_putc_(lcd_buf[i]);
    }
}

/* ---------------- 蜂鸣器（无源，必须给方波才会响） ---------------- */

static void beep(unsigned char times)
{
    unsigned char i;
    for (i = 0; i < times; i++) {
        BUZZER = 1;
        delay_us(400);
        BUZZER = 0;
        delay_us(400);
    }
}

/* ---------------- 重量换算（整数定点） ---------------- */

static long weight_10g(void)
{
    long d;
    unsigned long w;

    if (!(flags & F_CAL)) return 0;

    d = filtered_ad - ad_zero;
    if (d < 0) {
        w = (unsigned long)(-d) * 256UL / counts_q8;
        return -(long)w;
    }
    w = (unsigned long)d * 256UL / counts_q8;
    if (w > (unsigned long)tare10) {
        w -= (unsigned long)tare10;
    } else {
        w = 0;
    }
    return (long)w;
}

/* ---------------- 标定参数存取（板载 24C02，能用就用） ---------------- */

static void pack_long(unsigned char off, long v)
{
    ee_buf[off]     = (unsigned char)(v & 0xFF);
    ee_buf[off + 1] = (unsigned char)((v >> 8) & 0xFF);
    ee_buf[off + 2] = (unsigned char)((v >> 16) & 0xFF);
    ee_buf[off + 3] = (unsigned char)((v >> 24) & 0xFF);
}

static long unpack_long(unsigned char off)
{
    return (long)ee_buf[off] | ((long)ee_buf[off + 1] << 8) |
           ((long)ee_buf[off + 2] << 16) | ((long)ee_buf[off + 3] << 24);
}

static void save_cal(void)
{
    unsigned char i, chk = 0;

    ee_buf[0] = EE_MAGIC0;
    ee_buf[1] = EE_MAGIC1;
    pack_long(2, ad_zero);
    pack_long(6, ad_span);
    pack_long(10, (long)counts_q8);
    for (i = 0; i < 14; i++) {
        chk = (unsigned char)(chk + ee_buf[i]);
    }
    ee_buf[14] = chk;
    ee_buf[15] = 0;

    if (eeprom_write(0, ee_buf, 16)) {
        uart_puts("CAL saved to EEPROM\r\n");
    } else {
#if LCD_PARALLEL
        uart_puts("No EEPROM on parallel bus, cal kept in RAM only\r\n");
#else
        uart_puts("No EEPROM on this I2C bus, cal kept in RAM only\r\n");
#endif
    }
}

static unsigned char load_cal(void)
{
    unsigned char i, chk = 0;

    if (!eeprom_read(0, ee_buf, 16)) return 0;
    if (ee_buf[0] != EE_MAGIC0 || ee_buf[1] != EE_MAGIC1) return 0;
    for (i = 0; i < 14; i++) {
        chk = (unsigned char)(chk + ee_buf[i]);
    }
    if (chk != ee_buf[14]) return 0;

    ad_zero   = unpack_long(2);
    ad_span   = unpack_long(6);
    counts_q8 = (unsigned long)unpack_long(10);
    if (counts_q8 == 0) return 0;
    flags |= F_CAL;
    return 1;
}

/* ---------------- 标定动作 ---------------- */

static void do_tare(void)
{
    if (!(flags & F_CAL)) {
        uart_puts("TARE ignored: not calibrated yet\r\n");
        return;
    }
    tare10 = weight_10g();
    if (tare10 < 0) tare10 = 0;
    beep(1);
    uart_puts("TARE = ");
    uart_put_fixed(tare10);
    uart_puts(" g\r\n");
}

static void do_cal_zero(void)
{
    ad_zero = filtered_ad;
    state = ST_CAL_SPAN;
    beep(1);
    uart_puts("ZERO AD = ");
    uart_put_long(ad_zero);
    uart_puts("\r\nNow put the weight and press K4 (or send w)\r\n");
}

static void do_cal_span(void)
{
    long span = filtered_ad - ad_zero;

    if (span <= 0) {
        uart_puts("SPAN ERROR: value must grow. Check A+/A- wiring\r\n");
        beep(3);
        return;
    }
    ad_span = span;
    /* 每 0.1 克对应多少 AD 计数 ×256 */
    counts_q8 = (unsigned long)span * 256UL / (unsigned long)CAL_WEIGHT_10G;
    if (counts_q8 == 0) counts_q8 = 1;
    flags |= F_CAL;
    state = ST_NORMAL;
    beep(2);
    uart_puts("SPAN AD = ");
    uart_put_long(ad_span);
    uart_puts("\r\nCAL done: 0g -> ");
    uart_put_fixed(CAL_WEIGHT_10G);
    uart_puts(" g\r\n");
    save_cal();
}

/* ---------------- 按键扫描 ----------------
 * cur = 当前引脚电平(1 松开 / 0 按下)，mask = 该键对应的标志位。
 * 返回 1 表示"刚刚按下"。 */
static unsigned char key_event(unsigned char cur, unsigned char mask)
{
    unsigned char ev = 0;
    if (cur == 0) {
        if (flags & mask) ev = 1;
        flags &= (unsigned char)(~mask);
    } else {
        flags |= mask;
    }
    return ev;
}

/* ---------------- 串口命令 ---------------- */

static void print_help(void)
{
    uart_puts("KEYS: K3=tare  K4=cal(zero/span)  K5=debug/cancel\r\n");
    uart_puts("SER : z=zero  w=span  t=tare  d=debug  h=help\r\n");
}

/* ---------------- 主程序 ---------------- */

void main(void)
{
    unsigned char cur;
    unsigned int  serial_tick = 0;
    long w;

    uart_init();
    hx711_init();
    hx711_filter_reset();

    uart_puts("\r\n===== 51 SCALE FW v1.0 =====\r\n");
    uart_puts("Cal weight = ");
    uart_put_fixed(CAL_WEIGHT_10G);
    uart_puts(" g\r\n");

    /* --- 找屏 --- */
    lcd_scan();
#if LCD_PARALLEL
    if (lcd_init()) {
        uart_puts("LCD ready (parallel 4bit), digsel=0x");
        uart_put_hex8(lcd_digsel);
        uart_puts("\r\n");
    } else {
        uart_puts("LCD init failed\r\n");
    }
#else
    if (lcd_addr != 0) {
        uart_puts("I2C device found, addr = 0x");
        uart_put_hex8(lcd_addr);
        uart_puts("\r\n");
        if (lcd_init()) {
            uart_puts("LCD ready\r\n");
        }
    } else {
        uart_puts("NO I2C device found! Check SDA/SCL wiring\r\n");
    }
#endif

    /* --- 读回上次标定 --- */
    if (load_cal()) {
        uart_puts("Calibration loaded from EEPROM\r\n");
    } else {
        uart_puts("No saved calibration, please calibrate (K4)\r\n");
    }

    print_help();

    for (;;) {
        /* --- 取样 --- */
        if (hx711_read_raw(&raw_ad)) {
            filtered_ad = hx711_filter(raw_ad);
        }

        /* --- 按键 --- */
        cur = KEY_TARE;
        if (key_event(cur, F_PREV_T)) {
            if (state == ST_NORMAL) {
                do_tare();
            } else if (state == ST_CAL_ZERO) {
                do_cal_zero();
            }
        }
        cur = KEY_CAL;
        if (key_event(cur, F_PREV_C)) {
            if (state == ST_NORMAL) {
                state = ST_CAL_ZERO;
                beep(1);
                uart_puts("CAL STEP 1: keep it EMPTY, press K3 when stable\r\n");
            } else if (state == ST_CAL_SPAN) {
                do_cal_span();
            }
        }
        cur = KEY_DEBUG;
        if (key_event(cur, F_PREV_D)) {
            if (state != ST_NORMAL) {
                state = ST_NORMAL;
                uart_puts("Calibration cancelled\r\n");
            } else {
                flags ^= F_DEBUG;
                uart_puts((flags & F_DEBUG) ? "DEBUG ON\r\n" : "DEBUG OFF\r\n");
            }
        }

        /* --- 串口命令 --- */
        cur = uart_getc();
        if (cur) {
            if (cur == 'z' || cur == 'Z') {
                do_cal_zero();
            } else if (cur == 'w' || cur == 'W') {
                do_cal_span();
            } else if (cur == 't' || cur == 'T') {
                do_tare();
            } else if (cur == 'd' || cur == 'D') {
                flags ^= F_DEBUG;
            } else if (cur == 'h' || cur == 'H') {
                print_help();
            }
        }

        /* --- 串口状态输出（每 500ms）--- */
        serial_tick++;
        if (serial_tick >= 25) {
            serial_tick = 0;
            uart_puts("AD=");
            uart_put_hex32((unsigned long)raw_ad);
            uart_puts("  W=");
            uart_put_fixed(weight_10g());
            uart_puts("g");
            if (!(flags & F_CAL)) uart_puts("  [NOT CALIBRATED]");
            uart_puts("\r\n");
        }

        /* --- 刷新屏幕 --- */
        if (lcd_present) {
            /* 第二行：状态 */
            bl = 0;
            if (state == ST_CAL_ZERO) {
                bputs("STEP1 EMPTY LOAD");
            } else if (state == ST_CAL_SPAN) {
                bputs("STEP2 PUT ");
                bput_right(fmt_num(CAL_WEIGHT_10G, 1), 5);
                bputs("g");
            } else if (flags & F_DEBUG) {
                bputs("AD:");
                {
                    unsigned char i;
                    for (i = 0; i < 8; i++) {
                        bput(HEXD[(unsigned char)(((unsigned long)raw_ad >> ((7 - i) * 4)) & 0x0F)]);
                    }
                }
            } else if (!(flags & F_CAL)) {
                bputs("NEED CALIBRATE");
            } else {
                bputs("T:");
                bput_right(fmt_num(tare10, 1), 6);
                bputs("g READY");
            }
            lcd_show_line(1);

            /* 第一行：重量 */
            bl = 0;
            w = weight_10g();
            bputs("W:");
            bput_right(fmt_num(w, 1), 9);
            bputs(" g");
            lcd_show_line(0);
        }

        delay_ms(20);
    }
}
