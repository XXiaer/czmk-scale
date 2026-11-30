#include "config.h"
#include "hx711.h"

/* ================================================================
 *  HX711 24 位称重 ADC 驱动（模块型号 HW-031）
 *  证据：dd07947f9efdf5185468a2a7a3442bfe.jpg 背面丝印
 *        右侧 4 针自上而下：GND / DT / SCK / VCC
 *        左侧 6 焊盘自上而下：E+ / E- / A- / A+ / B- / B+
 *  时序要求：SCK 高低电平均 >= 0.2us；读之前必须等 DT(DOUT) 变低。
 * ================================================================ */

/* 滑动窗口中值滤波缓冲区（环形，保存最近 FILTER_LEN 个原始值）
 * 放在 idata（内部 RAM 高 128 字节），给 DSEG 留出堆栈空间。 */
static long IDATA filt_buf[FILTER_LEN];
static unsigned char filt_idx;
static unsigned char filt_count;

void hx711_init(void)
{
    HX711_SCK = 0;
    HX711_DT  = 1;      /* 写 1 = 准双向口进入高阻输入态 */
}

/* 非阻塞读取：DOUT 还是高说明芯片还没转换完，直接返回 0 */
unsigned char hx711_read_raw(long *out)
{
    unsigned char i;
    long val = 0;

    if (HX711_DT) {          /* DOUT 为高 = 数据还没就绪 */
        return 0;
    }

    HX711_SCK = 0;
    for (i = 0; i < 24; i++) {
        HX711_SCK = 1;
        NOP(); NOP();    /* >= 0.2us @12MHz */
        val <<= 1;
        HX711_SCK = 0;
        NOP(); NOP();
        if (HX711_DT) val++;
    }
    /* 第 25 个脉冲：选通道 A、增益 128 */
    HX711_SCK = 1;
    NOP(); NOP();
    HX711_SCK = 0;
    NOP(); NOP();

    /* 24 位补码转 32 位有符号 */
    if (val & 0x800000L) {
        val |= 0xFF000000L;
    }

    *out = val;
    return 1;
}

void hx711_filter_reset(void)
{
    unsigned char i;
    for (i = 0; i < FILTER_LEN; i++) {
        filt_buf[i] = 0;
    }
    filt_idx   = 0;
    filt_count = 0;
}

/* 滑动窗口中值滤波
 * 做法：统计每个元素"比它小的有几个"，正好等于 FILTER_LEN/2 的那个就是中位数。
 * 好处是只占一份数组的 RAM（51 的 RAM 只有 512 字节，很金贵），
 * 代价是每次 9x9=81 次比较，对 10Hz 的采样率完全无压力。 */
long hx711_filter(long val)
{
    unsigned char i, j, less;

    filt_buf[filt_idx] = val;
    filt_idx++;
    if (filt_idx >= FILTER_LEN) filt_idx = 0;
    if (filt_count < FILTER_LEN) {
        filt_count++;
        return val;          /* 窗口还没填满，先显示原始值 */
    }

    for (i = 0; i < FILTER_LEN; i++) {
        less = 0;
        for (j = 0; j < FILTER_LEN; j++) {
            if (filt_buf[j] < filt_buf[i]) less++;
        }
        if (less == FILTER_LEN / 2) return filt_buf[i];
    }
    return val;
}
