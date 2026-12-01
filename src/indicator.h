#ifndef INDICATOR_H
#define INDICATOR_H

#include <stdbool.h>
#include <stdint.h>

/*
 * 运行指示：PB12 呼吸灯 + PB8 蜂鸣器。
 * 所有函数都在 1 ms SysTick 上下文里调用，不阻塞。
 */
void indicator_init(void);
void indicator_tick_1ms(void);

/* 短鸣一声（进入编辑时）。 */
void indicator_beep_short(void);

/* 长鸣两声（到达目标温度时）。 */
void indicator_beep_double(void);

#endif
