#ifndef HX711_H
#define HX711_H

#include "config.h"

void    hx711_init(void);
unsigned char hx711_read_raw(long *out);   /* 非阻塞：有新数据返回 1 */
long    hx711_filter(long val);             /* 滑动窗口中值滤波 */
void    hx711_filter_reset(void);

#endif
