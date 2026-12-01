#ifndef UI_LOGIC_H
#define UI_LOGIC_H

#include <stdbool.h>
#include <stdint.h>

/* 蜂鸣事件：由 ui_tick_1ms 产生，主循环/SysTick 取走后驱动蜂鸣器。 */
#define UI_BEEP_NONE 0U
#define UI_BEEP_SHORT 1U
#define UI_BEEP_DOUBLE 2U

typedef struct {
    int16_t target_c;
    int16_t current_tenths_c;
    bool sensor_ok;
    bool editing;
    bool dirty;
    bool key_raw;
    bool key_pressed;
    bool rotated_while_pressed;
    uint8_t key_stable_ms;
    uint8_t encoder_previous;
    int8_t encoder_accumulator;

    /* 运行计时：确认目标后从 0 开始，到达目标或到 20:00 停止。 */
    uint16_t elapsed_s;
    uint16_t second_ms;
    uint16_t above_target_ms;
    bool timer_running;
    bool target_reached;

    uint8_t beep_event;
} UiState;

void ui_init(UiState *state, uint8_t encoder_phase);
void ui_tick_1ms(UiState *state, bool key_down, uint8_t encoder_phase);
void ui_set_current_tenths_c(UiState *state, int16_t temperature_tenths_c);
void ui_set_sensor_ok(UiState *state, bool sensor_ok);
bool ui_take_dirty(UiState *state);
uint8_t ui_take_beep(UiState *state);

#endif
