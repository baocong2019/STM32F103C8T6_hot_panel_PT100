#include <stdbool.h>
#include <stdint.h>

#include "stm32f10x.h"

#include "board.h"
#include "debug.h"
#include "indicator.h"
#include "max31865.h"
#include "oled.h"
#include "ui_logic.h"

static UiState ui_state;

void SysTick_Handler(void)
{
    uint8_t beep;

    board_systick_1ms();
    ui_tick_1ms(&ui_state, board_key_down(), board_encoder_phase());

    beep = ui_take_beep(&ui_state);
    if (beep == UI_BEEP_SHORT) {
        indicator_beep_short();
    } else if (beep == UI_BEEP_DOUBLE) {
        indicator_beep_double();
    }
    indicator_tick_1ms();
}

int main(void)
{
    bool oled_ready = false;
    bool sensor_ready = false;
    uint8_t sensor_misses = 0;
    uint32_t next_oled_attempt;
    uint32_t next_sensor_attempt;

    board_init();
    indicator_init();
    debug_init();
    debug_text("# hot-panel boot clk=");
    debug_u32(SystemCoreClock / 1000000U);
    debug_text("MHz baud=");
    debug_u32(DEBUG_UART_BAUDRATE);
    debug_end_line();

    ui_init(&ui_state, board_encoder_phase());
    board_start_tick();
    next_oled_attempt = board_millis() + 100U;
    next_sensor_attempt = board_millis();

    while (true) {
        uint32_t now = board_millis();

        if (!oled_ready && (int32_t)(now - next_oled_attempt) >= 0) {
            oled_ready = oled_init();
            next_oled_attempt = now + 1000U;
            if (oled_ready) {
                __disable_irq();
                ui_state.dirty = true;
                __enable_irq();
            }
        }

        /* MAX31865 未应答时每秒重试一次，与 OLED 的处理方式一致。 */
        if (!sensor_ready && (int32_t)(now - next_sensor_attempt) >= 0) {
            sensor_ready = max31865_init();
            sensor_misses = 0;
            next_sensor_attempt = now + 1000U;
        }

        if (sensor_ready) {
            Max31865Sample sample;

            max31865_poll(now);
            if (max31865_take_sample(&sample)) {
                __disable_irq();
                if (sample.valid) {
                    ui_set_current_tenths_c(&ui_state, sample.tenths_c);
                    ui_set_sensor_ok(&ui_state, true);
                    sensor_misses = 0;
                } else {
                    ui_set_sensor_ok(&ui_state, false);
                    /* 有故障位说明芯片还在，只是 RTD 开路/短路；只有数据离谱才怀疑掉线。 */
                    if (sample.fault == 0U) {
                        if (sensor_misses < 255U) {
                            ++sensor_misses;
                        }
                        if (sensor_misses >= 4U) {
                            sensor_ready = false;
                            next_sensor_attempt = now + 1000U;
                        }
                    } else {
                        sensor_misses = 0;
                    }
                }
                __enable_irq();
            }
        }

        if (oled_ready) {
            UiState display_state;
            bool redraw;

            __disable_irq();
            redraw = ui_take_dirty(&ui_state);
            display_state = ui_state;
            __enable_irq();

            if (redraw && !oled_render(&display_state)) {
                oled_ready = false;
                next_oled_attempt = board_millis() + 1000U;
                __disable_irq();
                ui_state.dirty = true;
                __enable_irq();
            }
        }
    }
}
