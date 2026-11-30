#ifndef UART_H
#define UART_H

#include "config.h"

void uart_init(void);
void uart_putc(char c);
void uart_puts(const char CODE *s);
void uart_put_long(long v);
void uart_put_hex8(unsigned char v);     /* 两位十六进制 */
void uart_put_hex32(unsigned long v);    /* 固定 8 位十六进制 */
void uart_put_fixed(long tenths);        /* 1234 -> "123.4" */
unsigned char uart_getc(void);           /* 无阻塞读一个字节，没有返回 0 */

/* 延时（Timer0 计时，12MHz 下 1us 精度） */
void delay_ms(unsigned int ms);
void delay_us(unsigned int us);

#endif
