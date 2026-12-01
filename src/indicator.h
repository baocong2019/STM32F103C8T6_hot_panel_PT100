#ifndef INDICATOR_H
#define INDICATOR_H

#include <stdbool.h>
#include <stdint.h>

/*
 * indicator.h —— 运行指示：呼吸灯 + 蜂鸣器
 *
 * 呼吸灯：PB12（BRE_LED，低电平点亮），软件 PWM 做明暗变化，表示程序在运行。
 * 蜂鸣器：PB8（BEEP，高电平响），支持“短鸣一声”和“长鸣两声”两种提示。
 *
 * 所有函数都设计成非阻塞：indicator_tick_1ms() 放在 1 ms SysTick 里，
 * 灯和蜂鸣器的时序都由软件状态机推进，不会占用主循环。
 */

void indicator_init(void);

/* 1 ms 调用：推进呼吸灯 PWM 和蜂鸣器节奏。 */
void indicator_tick_1ms(void);

/* 短鸣一声（进入编辑、准备调目标温度时）。 */
void indicator_beep_short(void);

/* 长鸣两声（到达目标温度时）。 */
void indicator_beep_double(void);

#endif
