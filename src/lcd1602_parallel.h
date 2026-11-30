#ifndef LCD1602_PARALLEL_H
#define LCD1602_PARALLEL_H

#include "config.h"

/* ================================================================
 *  LCD1602A 4 位并行驱动（零焊接直插版）
 *
 *  接法：屏左边那排 16 针公排针，直接插开发板正面丝印 "LCD1602" 的
 *        16 针排母。不用焊、不用杜邦线。
 *
 *  开发板背面丝印原文（唯一权威）：
 *      LCD1602：D0-D7 对应 P2.0-P2.7，E-P0.5，RW-P0.6，RS-P0.7
 *
 *  只用 D4-D7（P2.4-P2.7）走 4 位并行，把 P2.0-P2.3（数码管位选）锁死，
 *  免得数码管被随机选中后把 P0 上的 EN/RS 拉低、导致屏点不亮。
 *
 *  接口和 lcd1602_i2c.h 完全一样，main.c 不用改逻辑。
 *  代价：数码管不能和液晶屏同时用（板子丝印原话："因引脚共用，
 *  数码管显示和液晶屏不能同时使用"）——并行版下数码管干脆不亮。
 * ================================================================ */

/* 并行版没有 I2C 设备，lcd_addr 恒为 0；lcd_present = 1 表示屏已初始化 */
extern unsigned char lcd_addr;
extern unsigned char lcd_present;

/* 上电自检选出来的数码管位选值（写到 P2.0-P2.3）。
   0x0F = 一位都不选中（本板共阳、低有效，正常就是这个）
   0x00 = 全部选中（备用，正常不会选到这个） */
extern unsigned char lcd_digsel;

void lcd_scan(void);                  /* 并行版是空操作（没有总线可扫） */
unsigned char lcd_init(void);         /* 初始化屏幕，成功返回 1 */
void lcd_clear(void);
void lcd_goto(unsigned char row, unsigned char col);   /* row: 0 / 1 */
void lcd_puts(const char CODE *s);
void lcd_putc_(char c);
void lcd_write_at(unsigned char row, unsigned char col, const char CODE *s);
void lcd_backlight(unsigned char on);  /* 并行版背光由模块自己决定，这里不控制 */

/* 24C02 EEPROM：并行版没有 I2C 总线，板载 EEPROM 够不着，
   这两个函数固定返回 0，标定值自动降级为只存在 RAM 里。 */
unsigned char eeprom_read(unsigned char addr, unsigned char *buf, unsigned char len);
unsigned char eeprom_write(unsigned char addr, unsigned char *buf, unsigned char len);

#endif
