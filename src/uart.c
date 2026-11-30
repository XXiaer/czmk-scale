#include "config.h"
#include "uart.h"

/* ================================================================
 *  极简串口输出（不依赖 printf，省代码空间）
 *  TXD = P3.1，RXD = P3.0，板载 CH340 直接走 USB
 * ================================================================ */

void uart_init(void)
{
    SCON = 0x50;        /* 8 位数据 | 1 停止位 | 无校验，接收使能 */
    TMOD &= 0xF0;
    TMOD |= 0x20;       /* Timer1 = 8 位自动重装 */
    TH1  = UART_TH1;
    TL1  = 0x00;
    TR1  = 1;
    TI   = 1;           /* 让第一次 uart_putc 不卡 */
}

void uart_putc(char c)
{
    SBUF = (unsigned char)c;
    while (!TI) { ; }
    TI = 0;
}

void uart_puts(const char CODE *s)
{
    while (*s) {
        uart_putc(*s++);
    }
}

/* 带符号十进制 */
void uart_put_long(long v)
{
    unsigned char n, i;
    char t[12];

    if (v < 0) {
        uart_putc('-');
        v = -v;
    }
    if (v == 0) {
        uart_putc('0');
        return;
    }
    n = 0;
    while (v > 0 && n < 11) {
        t[n++] = (char)('0' + (unsigned char)(v % 10));
        v /= 10;
    }
    for (i = n; i > 0; i--) {
        uart_putc(t[i - 1]);
    }
}

/* 两位十六进制 */
void uart_put_hex8(unsigned char v)
{
    static const char CODE hexd[] = "0123456789ABCDEF";
    uart_putc(hexd[(v >> 4) & 0x0F]);
    uart_putc(hexd[v & 0x0F]);
}

/* 固定 8 位十六进制 */
void uart_put_hex32(unsigned long v)
{
    unsigned char i;
    static const char CODE hexd[] = "0123456789ABCDEF";
    for (i = 0; i < 8; i++) {
        uart_putc(hexd[(v >> ((7 - i) * 4)) & 0x0F]);
    }
}

/* 1234 -> "123.4" */
void uart_put_fixed(long tenths)
{
    unsigned char n, i;
    char t[12];
    long a = (tenths < 0) ? -tenths : tenths;

    n = 0;
    if (a == 0) {
        t[n++] = '0';
    } else {
        while (a > 0 && n < 11) {
            t[n++] = (char)('0' + (unsigned char)(a % 10));
            a /= 10;
        }
    }
    if (tenths < 0) uart_putc('-');
    if (n == 1) {
        uart_putc(t[0]);
        uart_putc('.');
        uart_putc('0');
    } else {
        for (i = n; i > 0; i--) {
            if (i == 1) uart_putc('.');
            uart_putc(t[i - 1]);
        }
    }
}

/* 无阻塞收一个字节，没有数据返回 0 */
unsigned char uart_getc(void)
{
    if (RI) {
        RI = 0;
        return SBUF;
    }
    return 0;
}

/* ---------------- 延时 ----------------
 * 用 Timer0 计时，12MHz 晶振下 1 个机器周期 = 1us，精度比 nop 可靠。
 * 本程序不使用任何中断，所以计时不会被中断打断。          */

void delay_us(unsigned int us)
{
    unsigned int reload;

    TR0 = 0;
    TMOD = (TMOD & 0xF0) | 0x01;   /* T0 方式1：16 位定时器 */
    reload = 65536UL - us;
    TH0  = (unsigned char)(reload >> 8);
    TL0  = (unsigned char)(reload & 0xFF);
    TF0  = 0;
    TR0  = 1;
    while (!TF0) { ; }
    TR0 = 0;
}

void delay_ms(unsigned int ms)
{
    while (ms--) {
        delay_us(1000);
    }
}
