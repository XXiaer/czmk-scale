#ifndef LCD1602_H
#define LCD1602_H

/* ================================================================
 *  屏幕驱动的统一入口
 *
 *  两种屏接法二选一，由 config.h 里的 LCD_PARALLEL 决定：
 *
 *    LCD_PARALLEL = 0（默认）→  lcd1602_i2c.c
 *        屏背面焊 PCF8574 转接板，走 I2C（P2.6=SDA / P2.7=SCL）。
 *        优点：不影响数码管。缺点：要焊排针 + 接 4 根杜邦线。
 *
 *    LCD_PARALLEL = 1        →  lcd1602_parallel.c
 *        屏左边那排 16 针公排针直接插开发板正面 "LCD1602" 排母，
 *        零焊接零杜邦线。
 *        代价：数码管会乱亮（板子丝印原话："因引脚共用，数码管显示和
 *        液晶屏不能同时使用"）；HX711 搬到 P3.2 / P3.7。
 *
 *  两个实现的对外接口完全一致，main.c 只需要换这一个 include。
 *  编译时切：python build.py --parallel
 * ================================================================ */

#include "config.h"

#if LCD_PARALLEL
#include "lcd1602_parallel.h"
#else
#include "lcd1602_i2c.h"
#endif

#endif
