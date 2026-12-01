/*
 * indicator.c —— 呼吸灯与蜂鸣器的软件实现
 *
 * 呼吸灯（PB12，低电平亮）：
 *   1 ms 节拍下做一个 20 ms 周期、20 级占空比的软件 PWM（50 Hz）；
 *   亮度按三角波在 0…20 级之间来回，2 s 完成一次“呼吸”。
 *   板上 LED 串了 10 kΩ，亮度不高；PWM 只是为了做出明暗渐变。
 *
 * 蜂鸣器（PB8，高电平响）：
 *   用一个小状态机表示“正在响 / 间隔 / 空闲”，
 *   短鸣 = 80 ms；双长鸣 = 300 ms 响 → 200 ms 停 → 300 ms 响。
 */

#include "indicator.h"

#include "board.h"

/* 呼吸灯参数：PWM 周期级数、单向斜坡步数（总周期 = 2 × 斜坡）。 */
#define BREATH_PWM_STEPS 20U
#define BREATH_RAMP_STEPS 50U
#define BREATH_STEPS (BREATH_RAMP_STEPS * 2U)

/* 蜂鸣器节奏（毫秒）。 */
#define BEEP_SHORT_MS 80U
#define BEEP_LONG_MS 300U
#define BEEP_GAP_MS 200U

static uint8_t pwm_ms;    /* PWM 周期内的当前毫秒位置 0…19 */
static uint8_t pwm_duty;  /* 当前亮度等级 0…20 */
static uint8_t breath_step; /* 呼吸三角波的位置 0…99 */

static uint8_t beep_phase;      /* 0 = 空闲，1 = 正在响，2 = 间隔 */
static uint16_t beep_left_ms;   /* 当前阶段还剩多少毫秒 */
static uint8_t beep_extra_long; /* 双长鸣时第二声还没响 */

void indicator_init(void)
{
    pwm_ms = 0U;
    pwm_duty = 0U;
    breath_step = 0U;
    beep_phase = 0U;
    beep_left_ms = 0U;
    beep_extra_long = 0U;
    board_bre_led(false);
    board_buzzer(false);
}

void indicator_beep_short(void)
{
    board_buzzer(true);
    beep_phase = 1U;
    beep_left_ms = BEEP_SHORT_MS;
    beep_extra_long = 0U;
}

void indicator_beep_double(void)
{
    board_buzzer(true);
    beep_phase = 1U;
    beep_left_ms = BEEP_LONG_MS;
    beep_extra_long = 1U;
}

void indicator_tick_1ms(void)
{
    /* ---------- 呼吸灯 ---------- */
    if (++pwm_ms >= BREATH_PWM_STEPS) {
        pwm_ms = 0U;
        if (++breath_step >= BREATH_STEPS) {
            breath_step = 0U;
        }
        /* 前 50 步亮度 0→20，后 50 步 20→0，形成三角波。 */
        if (breath_step < BREATH_RAMP_STEPS) {
            pwm_duty = (uint8_t)(breath_step * BREATH_PWM_STEPS / BREATH_RAMP_STEPS);
        } else {
            pwm_duty = (uint8_t)((BREATH_STEPS - breath_step) * BREATH_PWM_STEPS /
                                 BREATH_RAMP_STEPS);
        }
    }
    board_bre_led(pwm_ms < pwm_duty);

    /* ---------- 蜂鸣器 ---------- */
    if (beep_phase != 0U) {
        if (beep_left_ms > 0U) {
            --beep_left_ms;
        }
        if (beep_left_ms == 0U) {
            if (beep_phase == 1U) {
                /* 当前这一声结束 */
                board_buzzer(false);
                if (beep_extra_long != 0U) {
                    /* 双长鸣：进入 200 ms 间隔 */
                    beep_extra_long = 0U;
                    beep_phase = 2U;
                    beep_left_ms = BEEP_GAP_MS;
                } else {
                    beep_phase = 0U;
                }
            } else {
                /* 间隔结束，响第二声 */
                board_buzzer(true);
                beep_phase = 1U;
                beep_left_ms = BEEP_LONG_MS;
            }
        }
    }
}
