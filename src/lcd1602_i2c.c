#include "config.h"
#include "lcd1602_i2c.h"
#include "uart.h"

/* ================================================================
 *  PCF8574 + LCD1602A I2C 驱动
 *  证据：533401b10d1ba6c26c0538844e0e0da3.jpg 转接板背面丝印
 *        4 针 I2C 接口自左至右：VSS / VDD / SDA / SCK
 *  PCF8574 与 LCD1602 的连法（这类模块的通用接法）：
 *        P0=RS  P1=RW  P2=EN  P3=背光  P4..P7=D4..D7
 *  芯片型号被环氧盖住读不出来，所以上电先扫描 I2C 地址。
 * ================================================================ */

unsigned char lcd_addr    = 0;
unsigned char lcd_present = 0;

/* 24C02 的 7 位地址（板载 EEPROM 如果和屏挂在同一组线上就能读到） */
#define EEPROM_ADDR7 0x50

/* ---------------- 底层 I2C 位操作 ---------------- */

/* 半周期延时：约 50us（12MHz 下 48 个 nop + 循环开销）
 * 这样即使 SDA/SCL 没有外部上拉（靠 51 内部弱上拉）也能可靠通信；
 * 若你加了 4.7k 上拉电阻，可以把这里改小，屏刷新会更快。 */
static void i2c_delay(void)
{
    unsigned char i;
    for (i = 0; i < 4; i++) {
        NOP(); NOP(); NOP(); NOP(); NOP(); NOP();
        NOP(); NOP(); NOP(); NOP(); NOP(); NOP();
    }
}

static void i2c_start(void)
{
    LCD_SDA = 1;
    LCD_SCL = 1;
    i2c_delay();
    LCD_SDA = 0;
    i2c_delay();
    LCD_SCL = 0;
}

static void i2c_stop(void)
{
    LCD_SDA = 0;
    LCD_SCL = 1;
    i2c_delay();
    LCD_SDA = 1;
    i2c_delay();
}

/* 写一个字节，返回 1 = 收到 ACK，0 = 收到 NACK */
static unsigned char i2c_write_byte(unsigned char d)
{
    unsigned char i, ack;

    for (i = 0; i < 8; i++) {
        LCD_SDA = (d & 0x80) ? 1 : 0;
        i2c_delay();
        LCD_SCL = 1;
        i2c_delay();
        LCD_SCL = 0;
        d <<= 1;
    }
    /* 第 9 个时钟：主机放高，从机拉低表示 ACK */
    LCD_SDA = 1;
    i2c_delay();
    LCD_SCL = 1;
    i2c_delay();
    ack = LCD_SDA;          /* 0 = ACK */
    LCD_SCL = 0;
    return ack ? 0 : 1;
}

/* ---------------- PCF8574 ---------------- */

static void pcf8574_write(unsigned char value)
{
    i2c_start();
    i2c_write_byte((unsigned char)(lcd_addr << 1));   /* 写地址 */
    i2c_write_byte(value);
    i2c_stop();
}

/* 扫描总线找 PCF8574（0x20~0x3F 覆盖 PCF8574 / PCF8574A 的全部地址组合） */
void lcd_scan(void)
{
    unsigned char a;

    lcd_addr = 0;
    for (a = I2C_SCAN_LOW; a <= I2C_SCAN_HIGH; a++) {
        i2c_start();
        if (i2c_write_byte((unsigned char)(a << 1))) {
            i2c_stop();
            lcd_addr = a;
            return;
        }
        i2c_stop();
    }
}

/* ---------------- LCD1602 ---------------- */

/* 送 4 位（高 4 位在 P4-P7），rs=1 数据 / rs=0 命令 */
static void lcd_write4(unsigned char nib, unsigned char rs)
{
    unsigned char v = (unsigned char)((nib & 0x0F) << 4);  /* P4-P7 = D4-D7 */
    if (rs) v |= 0x01;                                     /* P0 = RS */

    pcf8574_write((unsigned char)(v | 0x04));              /* P2 = EN = 1 */
    i2c_delay();
    pcf8574_write(v);                                      /* P2 = EN = 0 */
    i2c_delay();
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

unsigned char lcd_init(void)
{
    unsigned char i;

    if (lcd_addr == 0) return 0;

    /* 上电先关背光，避免乱闪 */
    pcf8574_write(LCD_BACKLIGHT_ON ? 0x08 : 0x00);

    for (i = 0; i < 3; i++) {          /* 8 位模式复位 */
        lcd_write4(0x03, 0);
        delay_ms(5);
    }
    lcd_write4(0x02, 0);               /* 切到 4 位模式 */
    delay_ms(1);

    lcd_cmd(0x28);   /* 4 位 / 2 行 / 5x8 */
    lcd_cmd(0x08);   /* 显示关闭 */
    lcd_cmd(0x01);   /* 清屏 */
    delay_ms(5);
    lcd_cmd(0x06);   /* 光标右移, 不移屏 */
    lcd_cmd(0x0C);   /* 开显示, 无光标 */

    lcd_present = 1;
    return 1;
}

void lcd_clear(void)
{
    lcd_cmd(0x01);
    delay_ms(5);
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
    pcf8574_write(on ? 0x08 : 0x00);
}

/* ---------------- 24C02 EEPROM ----------------
 * 板载 24C02 是否和屏共用这组 I2C 线，照片上没写死，
 * 所以这里做成"能用就用，不能用就跳过"，不会影响主功能。 */

unsigned char eeprom_read(unsigned char addr, unsigned char *buf, unsigned char len)
{
    unsigned char i;

    if (lcd_addr == 0) return 0;

    i2c_start();
    if (!i2c_write_byte((unsigned char)(EEPROM_ADDR7 << 1))) {
        i2c_stop();
        return 0;
    }
    i2c_write_byte(addr);
    i2c_stop();

    i2c_start();
    if (!i2c_write_byte((unsigned char)((EEPROM_ADDR7 << 1) | 1))) {
        i2c_stop();
        return 0;
    }
    for (i = 0; i < len; i++) {
        unsigned char d = 0xFF;
        unsigned char b;
        for (b = 0; b < 8; b++) {
            LCD_SDA = 1;
            i2c_delay();
            LCD_SCL = 1;
            i2c_delay();
            d = (unsigned char)((d << 1) | (LCD_SDA ? 1 : 0));
            LCD_SCL = 0;
        }
        buf[i] = d;
    }
    i2c_stop();
    return 1;
}

unsigned char eeprom_write(unsigned char addr, unsigned char *buf, unsigned char len)
{
    unsigned char i;

    if (lcd_addr == 0) return 0;

    i2c_start();
    if (!i2c_write_byte((unsigned char)(EEPROM_ADDR7 << 1))) {
        i2c_stop();
        return 0;
    }
    i2c_write_byte(addr);
    for (i = 0; i < len; i++) {
        if (!i2c_write_byte(buf[i])) {
            i2c_stop();
            return 0;
        }
    }
    i2c_stop();
    delay_ms(5);
    return 1;
}
