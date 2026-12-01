#include "ui_logic.h"

#include "app_config.h"

static const int8_t encoder_transition[16] = {
    0, 1, -1, 0,
    -1, 0, 0, 1,
    1, 0, 0, -1,
    0, -1, 1, 0
};

void ui_init(UiState *state, uint8_t encoder_phase)
{
    state->target_c = TARGET_DEFAULT_C;
    state->current_tenths_c = 0;
    state->sensor_ok = false;
    state->editing = false;
    state->dirty = true;
    state->key_raw = false;
    state->key_pressed = false;
    state->rotated_while_pressed = false;
    state->key_stable_ms = 0;
    state->encoder_previous = encoder_phase & 3U;
    state->encoder_accumulator = 0;

    state->elapsed_s = 0U;
    state->second_ms = 0U;
    state->above_target_ms = 0U;
    state->timer_running = false;
    state->target_reached = false;
    state->beep_event = UI_BEEP_NONE;
}

static void ui_apply_rotation(UiState *state, int8_t direction)
{
    int16_t step = state->key_pressed ? TARGET_HELD_STEP_C : TARGET_STEP_C;
    int32_t next_target;

    if (state->key_pressed || state->key_raw) {
        state->rotated_while_pressed = true;
    }
    if (!state->editing) {
        return;
    }

    next_target = (int32_t)state->target_c + (int32_t)direction * step;
    if (next_target < TARGET_MIN_C) {
        next_target = TARGET_MIN_C;
    } else if (next_target > TARGET_MAX_C) {
        next_target = TARGET_MAX_C;
    }
    if (next_target != state->target_c) {
        state->target_c = (int16_t)next_target;
        state->dirty = true;
    }
}

/* 单击（按下再松开）：在“调温”和“确认”之间切换。 */
static void ui_handle_click(UiState *state)
{
    state->editing = !state->editing;
    state->dirty = true;

    if (state->editing) {
        /* 进入编辑、准备调目标温度：短鸣一声，计时暂停。 */
        state->beep_event = UI_BEEP_SHORT;
        state->timer_running = false;
        state->above_target_ms = 0U;
    } else {
        /* 单击确认：计时从 0 开始。 */
        state->elapsed_s = 0U;
        state->second_ms = 0U;
        state->above_target_ms = 0U;
        state->timer_running = true;
        state->target_reached = false;
    }
}

static void ui_update_timer(UiState *state)
{
    if (!state->timer_running) {
        return;
    }

    if (state->second_ms < 1000U) {
        ++state->second_ms;
    }
    if (state->second_ms >= 1000U) {
        state->second_ms = 0U;
        if (state->elapsed_s < RUN_TIMER_MAX_SECONDS) {
            ++state->elapsed_s;
            state->dirty = true;
            if (state->elapsed_s >= RUN_TIMER_MAX_SECONDS) {
                /* 到 20:00 封顶，不再增加。 */
                state->timer_running = false;
            }
        }
    }

    if (!state->timer_running) {
        return;
    }

    /* 连续 TARGET_REACH_HOLD_MS 达到目标温度才算到达，避免噪声误触发。 */
    if (state->sensor_ok &&
        state->current_tenths_c >= (int16_t)(state->target_c * 10)) {
        if (state->above_target_ms < TARGET_REACH_HOLD_MS) {
            ++state->above_target_ms;
        }
        if (state->above_target_ms >= TARGET_REACH_HOLD_MS) {
            state->timer_running = false;
            state->target_reached = true;
            state->beep_event = UI_BEEP_DOUBLE;
            state->dirty = true;
        }
    } else {
        state->above_target_ms = 0U;
    }
}

void ui_tick_1ms(UiState *state, bool key_down, uint8_t encoder_phase)
{
    uint8_t current_phase = encoder_phase & 3U;
    int8_t transition;

    if (key_down != state->key_raw) {
        state->key_raw = key_down;
        state->key_stable_ms = 0;
    } else if (state->key_stable_ms < 20U) {
        ++state->key_stable_ms;
        if (state->key_stable_ms == 20U && state->key_pressed != key_down) {
            state->key_pressed = key_down;
            if (!key_down) {
                if (!state->rotated_while_pressed) {
                    ui_handle_click(state);
                }
                state->rotated_while_pressed = false;
            }
        }
    }

    transition = encoder_transition[(state->encoder_previous << 2U) | current_phase];
    if (current_phase != state->encoder_previous && transition == 0) {
        state->encoder_accumulator = 0;
    } else {
        state->encoder_accumulator += transition;
    }
    state->encoder_previous = current_phase;

    if (state->encoder_accumulator >= 4) {
        state->encoder_accumulator = 0;
        ui_apply_rotation(state, EC11_REVERSE_DIRECTION ? -1 : 1);
    } else if (state->encoder_accumulator <= -4) {
        state->encoder_accumulator = 0;
        ui_apply_rotation(state, EC11_REVERSE_DIRECTION ? 1 : -1);
    }

    ui_update_timer(state);
}

void ui_set_current_tenths_c(UiState *state, int16_t temperature_tenths_c)
{
    if (state->current_tenths_c != temperature_tenths_c) {
        state->current_tenths_c = temperature_tenths_c;
        state->dirty = true;
    }
}

void ui_set_sensor_ok(UiState *state, bool sensor_ok)
{
    if (state->sensor_ok != sensor_ok) {
        state->sensor_ok = sensor_ok;
        state->dirty = true;
    }
}

bool ui_take_dirty(UiState *state)
{
    bool was_dirty = state->dirty;
    state->dirty = false;
    return was_dirty;
}

uint8_t ui_take_beep(UiState *state)
{
    uint8_t event = state->beep_event;

    state->beep_event = UI_BEEP_NONE;
    return event;
}
