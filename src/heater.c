/*
 * heater.c —— 加热片的时间比例控制 + PID
 *
 * 为什么用“时间比例”而不是高频 PWM：
 *   加热片热惯性很大，1 s 窗口内通断一次就足够平滑；MOS 开关损耗小，
 *   也不会像高频 PWM 那样在 24 V 线上产生干扰。
 *
 * PID 结构（位置式、采样周期 = 窗口长度）：
 *   e(t)  = 目标温度 - 当前温度
 *   P     = KP * e
 *   I     = KI * ∫e dt
 *   D     = -KD * d(当前温度)/dt     （微分作用在测量值上，避免设定值突变时冲击）
 *   duty  = clamp(P + I + D, 0, 100 %)
 *
 * 抗积分饱和：输出已经顶到 100 % 且温度仍在目标以下时冻结积分，
 * 否则从室温一路升温时积分会攒满，到目标附近必然冲过头。
 */

#include "heater.h"

#include "app_config.h"
#include "board.h"

/* 输入（由主循环通过 heater_set_inputs 更新，单位 0.1 °C）。 */
static bool enabled;
static int16_t target_tenths;
static int16_t current_tenths;
static bool sensor_ok;

/* PID 内部状态。 */
static float integral;            /* 积分累积量，单位 °C·s */
static float last_measured;       /* 上一次的测量值（°C），算微分用 */
static float derivative_filtered; /* 一阶低通后的温度变化率，°C/s */
static bool pid_primed;           /* 是否已经记录过第一拍测量值 */

/* 输出与窗口计时。 */
static uint16_t duty_permille; /* 0–1000，对应 0–100 % */
static uint16_t window_ms;     /* 当前窗口内已经过去的毫秒数 */
static uint16_t on_time_ms;    /* 本窗口的导通时长，窗口起点锁存 */

void heater_init(void)
{
    enabled = false;
    target_tenths = 0;
    current_tenths = 0;
    sensor_ok = false;

    integral = 0.0f;
    last_measured = 0.0f;
    derivative_filtered = 0.0f;
    pid_primed = false;

    duty_permille = 0U;
    window_ms = 0U;
    on_time_ms = 0U;

    board_heater(false);
}

void heater_set_enabled(bool on)
{
    enabled = on;
}

void heater_set_inputs(int16_t target_tenths_c, int16_t current_tenths_c, bool ok)
{
    target_tenths = target_tenths_c;
    current_tenths = current_tenths_c;
    sensor_ok = ok;
}

uint16_t heater_duty_permille(void)
{
    return duty_permille;
}

bool heater_is_enabled(void)
{
    return enabled;
}

/*
 * 窗口起点调一次 PID。
 * 这里用软件浮点（Cortex-M3 没有 FPU），但每秒只跑一次，耗时可以忽略。
 */
static void heater_pid_step(void)
{
    const float dt = (float)HEATER_PWM_WINDOW_MS / 1000.0f;
    float measured;
    float error;
    float p;
    float i;
    float d;
    float output;
    float raw_derivative;

    /* 没使能或传感器无效：直接关断，并清掉积分/微分状态。 */
    if (!enabled || !sensor_ok) {
        integral = 0.0f;
        derivative_filtered = 0.0f;
        pid_primed = false;
        duty_permille = 0U;
        return;
    }

    measured = (float)current_tenths / 10.0f;
    error = (float)(target_tenths - current_tenths) / 10.0f;

    /* 超温保护：比目标高太多或超过量程上限，直接关断。 */
    if (error < -(float)HEATER_OVERSHOOT_CUT_C ||
        measured > (float)HEATER_MAX_TEMP_C) {
        integral = 0.0f;
        derivative_filtered = 0.0f;
        pid_primed = false;
        duty_permille = 0U;
        return;
    }

    /* 第一拍只记录基准值，不产生微分冲击。 */
    if (!pid_primed) {
        last_measured = measured;
        derivative_filtered = 0.0f;
        pid_primed = true;
    }

    /* 微分用测量值的变化率并做一阶低通，抑制 0.1 °C 量化噪声。 */
    raw_derivative = (measured - last_measured) / dt;
    derivative_filtered += HEATER_PID_D_ALPHA * (raw_derivative - derivative_filtered);
    last_measured = measured;

    p = HEATER_PID_KP * error;
    i = HEATER_PID_KI * integral;
    d = -HEATER_PID_KD * derivative_filtered;
    output = p + i + d;

    /*
     * 抗积分饱和：输出已经顶到 100 % 且温度仍在目标以下时冻结积分，
     * 这样从室温一路升温到目标附近时不会带着满积分冲过头。
     */
    if (!(output >= 100.0f && error > 0.0f)) {
        integral += error * dt;
        if (integral < 0.0f) {
            integral = 0.0f; /* 加热器不能制冷，负积分没有意义 */
        }
        if (HEATER_PID_KI * integral > 100.0f) {
            integral = 100.0f / HEATER_PID_KI; /* 积分项最多到 100 % */
        }
    }

    i = HEATER_PID_KI * integral;
    output = p + i + d;
    if (output > 100.0f) {
        output = 100.0f;
    } else if (output < 0.0f) {
        output = 0.0f;
    }

    duty_permille = (uint16_t)(output * 10.0f + 0.5f);
}

/*
 * 每毫秒调用：
 *   - window_ms == 0 时（窗口起点）跑 PID，并把占空比换算成本窗口的导通毫秒数；
 *   - 窗口内前 on_time_ms 毫秒导通，其余时间关断；
 *   - 窗口结束时 window_ms 归零，进入下一个周期。
 */
void heater_tick_1ms(void)
{
    if (window_ms == 0U) {
        heater_pid_step();
        on_time_ms = (uint16_t)(((uint32_t)duty_permille * HEATER_PWM_WINDOW_MS) / 1000U);
    }

    board_heater(enabled && window_ms < on_time_ms);

    ++window_ms;
    if (window_ms >= HEATER_PWM_WINDOW_MS) {
        window_ms = 0U;
    }
}
