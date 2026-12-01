#ifndef HEATER_H
#define HEATER_H

#include <stdbool.h>
#include <stdint.h>

/*
 * heater.h —— 加热片控制（时间比例 + PID）
 *
 * 硬件：PB1（PT_IO）→ PC817 光耦 → SM4184 低边 MOS，高电平导通。
 * 控制：每个 HEATER_PWM_WINDOW_MS（默认 1 s）窗口内按占空比通断，
 *       PID 输出 0–100 % 对应窗口内导通 0–1000 ms。
 *
 * 使用顺序：
 *   1. heater_init()；
 *   2. 主循环用 heater_set_inputs() 更新目标/当前温度和传感器状态；
 *   3. 单击确认目标后 heater_set_enabled(true)；
 *   4. SysTick 里每 1 ms 调一次 heater_tick_1ms()。
 */

void heater_init(void);

/* 由主循环更新：目标温度、当前温度（均为 0.1 °C）和传感器状态。 */
void heater_set_inputs(int16_t target_tenths_c, int16_t current_tenths_c, bool sensor_ok);

/* 确认目标温度后才允许加热；false 时立即关断输出。 */
void heater_set_enabled(bool enabled);

/* 1 ms 调用：推进窗口，并在窗口起点跑一次 PID。 */
void heater_tick_1ms(void);

/* 当前输出占空比，0–1000 对应 0–100 %（供串口打印/调试用）。 */
uint16_t heater_duty_permille(void);

/* 加热是否已使能（供调试用）。 */
bool heater_is_enabled(void);

#endif
