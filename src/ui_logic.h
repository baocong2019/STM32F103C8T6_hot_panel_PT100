#ifndef UI_LOGIC_H
#define UI_LOGIC_H

#include <stdbool.h>
#include <stdint.h>

/*
 * ui_logic.h —— 交互状态机（与硬件无关）
 *
 * 负责：编码器正交解码、按键消抖、单击/长按旋转的语义、目标温度编辑、
 *       运行计时、到达判定，以及“要不要响”的蜂鸣事件。
 * 这个文件不直接碰 GPIO，方便单独测试或移植。
 *
 * 单击语义：
 *   VIEW  --单击-->  EDIT（目标反白，短鸣一声，计时暂停）
 *   EDIT  --单击-->  VIEW（确认目标，计时从 0 开始，允许加热）
 *
 * 计时语义：
 *   确认后每秒 +1，直到当前温度连续 1 s 达到目标（长鸣两声、停止计时），
 *   或到 20:00 封顶；到位后标签变 DONE，加热继续按 PID 保温。
 */

/* 蜂鸣事件：由 ui_tick_1ms 产生，SysTick 主循环取走后驱动蜂鸣器。 */
#define UI_BEEP_NONE 0U
#define UI_BEEP_SHORT 1U  /* 进入编辑时短鸣一声 */
#define UI_BEEP_DOUBLE 2U /* 到达目标时长鸣两声 */

typedef struct {
    /* ---- 温度与显示 ---- */
    int16_t target_c;        /* 目标温度，°C，范围 0–200 */
    int16_t current_tenths_c;/* 当前温度，0.1 °C */
    bool sensor_ok;          /* 传感器读数是否有效；false 时屏幕显示 "--.-" */
    bool editing;            /* 是否处于编辑（调目标温度）状态 */
    bool dirty;              /* 界面需要重画 */

    /* ---- 按键消抖 ---- */
    bool key_raw;            /* 最近一次采样到的原始电平（按下=true） */
    bool key_pressed;        /* 消抖后的按键状态 */
    bool rotated_while_pressed; /* 按住期间是否转过，用来区分“单击”和“按住旋转” */
    uint8_t key_stable_ms;   /* 电平稳定了多少毫秒，20 ms 判定一次 */

    /* ---- 编码器正交解码 ---- */
    uint8_t encoder_previous;  /* 上一次的 A/B 相（bit0=A, bit1=B） */
    int8_t encoder_accumulator;/* 正交累计值，±4 视为一格 */

    /* ---- 运行计时 ---- */
    uint16_t elapsed_s;      /* 已运行的秒数，0–1200 */
    uint16_t second_ms;      /* 秒内毫秒累加，满 1000 进一秒 */
    uint16_t above_target_ms;/* 连续达到目标的毫秒数，满 1 s 判“到达” */
    bool timer_running;      /* 计时是否在走 */
    bool target_reached;     /* 是否已到达目标（显示 DONE） */
    bool heating_started;    /* 是否已确认过目标（置位后允许加热） */

    /* ---- 蜂鸣事件 ---- */
    uint8_t beep_event;      /* UI_BEEP_xxx，取走后清零 */
} UiState;

/* 初始化：目标温度取默认值，其余状态清零。 */
void ui_init(UiState *state, uint8_t encoder_phase);

/* 1 ms 调用：处理按键/编码器，并推进计时与到达判定。 */
void ui_tick_1ms(UiState *state, bool key_down, uint8_t encoder_phase);

/* 主循环收到一次有效采样后调用，更新当前温度（0.1 °C）。 */
void ui_set_current_tenths_c(UiState *state, int16_t temperature_tenths_c);

/* 主循环根据采样结果调用，决定屏幕显示真实读数还是 "--.-"。 */
void ui_set_sensor_ok(UiState *state, bool sensor_ok);

/* 取走“需要重画”标志（读后清零）。 */
bool ui_take_dirty(UiState *state);

/* 取走蜂鸣事件（读后清零）。 */
uint8_t ui_take_beep(UiState *state);

#endif
