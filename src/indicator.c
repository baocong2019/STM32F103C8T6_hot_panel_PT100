#include "indicator.h"

#include "board.h"

/*
 * 呼吸灯：软件 PWM。20 ms 一个周期（50 Hz），20 级占空比；
 * 亮度按三角波在 0…20 之间来回，2 s 走完一次呼吸。
 */
#define BREATH_PWM_STEPS 20U
#define BREATH_RAMP_STEPS 50U
#define BREATH_STEPS (BREATH_RAMP_STEPS * 2U)

/* 蜂鸣器节奏（毫秒）。 */
#define BEEP_SHORT_MS 80U
#define BEEP_LONG_MS 300U
#define BEEP_GAP_MS 200U

static uint8_t pwm_ms;
static uint8_t pwm_duty;
static uint8_t breath_step;

static uint8_t beep_phase;      /* 0 = 空闲，1 = 响，2 = 间隔 */
static uint16_t beep_left_ms;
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
    /* 呼吸灯：pwm_ms 在 0…19 之间循环，小于 duty 时点亮。 */
    if (++pwm_ms >= BREATH_PWM_STEPS) {
        pwm_ms = 0U;
        if (++breath_step >= BREATH_STEPS) {
            breath_step = 0U;
        }
        if (breath_step < BREATH_RAMP_STEPS) {
            pwm_duty = (uint8_t)(breath_step * BREATH_PWM_STEPS / BREATH_RAMP_STEPS);
        } else {
            pwm_duty = (uint8_t)((BREATH_STEPS - breath_step) * BREATH_PWM_STEPS /
                                 BREATH_RAMP_STEPS);
        }
    }
    board_bre_led(pwm_ms < pwm_duty);

    /* 蜂鸣器节奏状态机。 */
    if (beep_phase != 0U) {
        if (beep_left_ms > 0U) {
            --beep_left_ms;
        }
        if (beep_left_ms == 0U) {
            if (beep_phase == 1U) {
                board_buzzer(false);
                if (beep_extra_long != 0U) {
                    beep_extra_long = 0U;
                    beep_phase = 2U;
                    beep_left_ms = BEEP_GAP_MS;
                } else {
                    beep_phase = 0U;
                }
            } else {
                board_buzzer(true);
                beep_phase = 1U;
                beep_left_ms = BEEP_LONG_MS;
            }
        }
    }
}
