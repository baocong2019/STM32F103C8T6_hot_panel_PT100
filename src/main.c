/*
 * main.c —— 程序入口与主循环
 *
 * 运行结构：
 *   1. 初始化：board（GPIO/SPI1）→ indicator（呼吸灯/蜂鸣器）→ heater（加热）→ debug（串口）
 *   2. 启动 1 ms SysTick；
 *   3. 主循环做四件事：
 *        - 把 UI 状态里的目标温度/当前温度/是否开始加热推给 heater；
 *        - 每秒打印一行加热状态，供 PID 整定；
 *        - 初始化/重试 OLED 与 MAX31865；
 *        - 有脏标志时把界面画到 OLED。
 *
 * 所有“1 ms 节奏”的事情（按键消抖、编码器解码、计时、呼吸灯、蜂鸣器节奏、
 * 加热窗口）都放在 SysTick_Handler 里，主循环只做会阻塞的 I/O。
 */

#include <stdbool.h>
#include <stdint.h>

#include "stm32f10x.h"

#include "board.h"
#include "debug.h"
#include "heater.h"
#include "indicator.h"
#include "max31865.h"
#include "oled.h"
#include "ui_logic.h"

/* 全局 UI 状态：SysTick 中断和主循环都会访问，跨上下文读写时关中断保护。 */
static UiState ui_state;

/*
 * 1 ms 节拍中断：所有实时性要求高、又不能阻塞的工作都在这里。
 * 注意这里只做纯计算和寄存器写，不调用串口打印/OLED 这类阻塞操作。
 */
void SysTick_Handler(void)
{
    uint8_t beep;

    board_systick_1ms();
    ui_tick_1ms(&ui_state, board_key_down(), board_encoder_phase());

    /* UI 层只产生“事件”，由这里翻译成蜂鸣器动作。 */
    beep = ui_take_beep(&ui_state);
    if (beep == UI_BEEP_SHORT) {
        indicator_beep_short();
    } else if (beep == UI_BEEP_DOUBLE) {
        indicator_beep_double();
    }

    indicator_tick_1ms(); /* 呼吸灯 PWM + 蜂鸣器节奏 */
    heater_tick_1ms();    /* 加热窗口计时，窗口起点跑一次 PID */
}

int main(void)
{
    bool oled_ready = false;
    bool sensor_ready = false;
    uint8_t sensor_misses = 0;
    uint32_t next_oled_attempt;
    uint32_t next_sensor_attempt;
    uint32_t next_heater_log;
    int16_t target_tenths;
    int16_t current_tenths;
    bool sensor_ok;
    bool heating;

    board_init();
    indicator_init();
    heater_init();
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
    next_heater_log = board_millis() + 2000U;

    while (true) {
        uint32_t now = board_millis();

        /*
         * 把目标/当前温度和“是否已确认加热”推给加热模块。
         * 这些字段在中断里也会被修改，所以复制到局部变量时关一下中断，
         * 保证拿到的是同一时刻的一致快照。
         */
        __disable_irq();
        target_tenths = (int16_t)(ui_state.target_c * 10);
        current_tenths = ui_state.current_tenths_c;
        sensor_ok = ui_state.sensor_ok;
        heating = ui_state.heating_started;
        __enable_irq();

        heater_set_inputs(target_tenths, current_tenths, sensor_ok);
        heater_set_enabled(heating);

        /*
         * 每秒打印一次加热状态，方便整定 PID：
         *   duty  当前输出百分比（0–100）
         *   err   目标 − 当前（°C，带一位小数）
         *   sp    目标温度；pv 当前温度；en 是否已经确认开始加热
         */
        if ((int32_t)(now - next_heater_log) >= 0) {
            next_heater_log = now + 1000U;
            debug_text("[ht] duty=");
            debug_fixed((int32_t)heater_duty_permille(), 1);
            debug_text(" err=");
            debug_fixed((int32_t)target_tenths - (int32_t)current_tenths, 1);
            debug_text(" sp=");
            debug_fixed(target_tenths, 1);
            debug_text(" pv=");
            debug_fixed(current_tenths, 1);
            debug_text(" en=");
            debug_u32(heating ? 1U : 0U);
            debug_end_line();
        }

        /*
         * OLED 初始化：上电 100 ms 后第一次尝试；失败则每秒重试，
         * 插好屏幕后无需复位即可自动恢复。
         */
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

        /*
         * 传感器采样：max31865_poll 是非阻塞状态机（偏置 10 ms → 转换 72 ms），
         * 每 500 ms 产出一次结果；take_sample 取到结果后更新 UI。
         */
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

        /*
         * 刷新 OLED：只有“脏”的时候才重画。
         * 先关中断把状态复制出来，再开中断去慢慢写 I²C，
         * 这样中断里继续更新 ui_state 不会和显示内容打架。
         */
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
