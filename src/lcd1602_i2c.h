#ifndef LCD1602_I2C_H
#define LCD1602_I2C_H

#include "config.h"

extern unsigned char lcd_addr;        /* 扫描到的 PCF8574 7 位地址，0 = 没找到 */
extern unsigned char lcd_present;     /* 1 = 屏已找到并初始化成功 */

void lcd_scan(void);                  /* 扫描 I2C 总线找 PCF8574 */
unsigned char lcd_init(void);         /* 初始化屏幕，成功返回 1 */
void lcd_clear(void);
void lcd_goto(unsigned char row, unsigned char col);   /* row: 0 / 1 */
void lcd_puts(const char CODE *s);
void lcd_putc_(char c);
void lcd_write_at(unsigned char row, unsigned char col, const char CODE *s);
void lcd_backlight(unsigned char on);

/* 24C02 EEPROM（板载，若挂在同一组 I2C 上就能用，读不到会自动跳过） */
unsigned char eeprom_read(unsigned char addr, unsigned char *buf, unsigned char len);
unsigned char eeprom_write(unsigned char addr, unsigned char *buf, unsigned char len);

#endif
