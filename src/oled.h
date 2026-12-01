#ifndef OLED_H
#define OLED_H

#include <stdbool.h>

#include "ui_logic.h"

/*
 * oled.h —— SSD1315 128×64 I²C OLED 驱动
 *
 * 软件 I²C（PB3=SDA、PB4=SCL），只写不读显存，靠页差异刷新。
 * 这两个函数都会阻塞几毫秒到几十毫秒，只能在主循环里调用。
 */

/* 发送初始化命令；返回 false 表示屏幕没有应答（未接/地址不对/接线问题）。 */
bool oled_init(void);

/* 按 UI 状态画一帧，并只把内容变化的页写到屏幕；返回 false 表示 I²C 失败。 */
bool oled_render(const UiState *state);

#endif
