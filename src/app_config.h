#ifndef APP_CONFIG_H
#define APP_CONFIG_H

/*
 * app_config.h —— 全工程可调参数集中在这里
 *
 * 改这里就能调整：OLED 地址、编码器方向、目标温度范围、PT100 量程、
 * 串口调试开关、运行计时上限、加热 PID 参数与安全阈值。
 * 其余源文件不应再出现“魔法数字”。
 */

/* OLED 的 I²C 地址：0x3C 或 0x3D，取决于模块的地址选择焊盘。 */
#define OLED_I2C_ADDRESS 0x3CU

/* 编码器方向：右转目标变大时为 0；如果实际右转变小，改成 1。 */
#define EC11_REVERSE_DIRECTION 0

/* 目标温度：范围 0–200 °C，上电默认 180 °C；单击一格 ±1，按住旋转一格 ±10。 */
#define TARGET_MIN_C 0
#define TARGET_MAX_C 200
#define TARGET_DEFAULT_C 180
#define TARGET_STEP_C 1
#define TARGET_HELD_STEP_C 10

/*
 * MAX31865 + PT100。模块（或板载 U9）上的参考电阻 R28 是 430 Ω，对应 PT100；
 * 若换成 PT1000 版本请把 MAX31865_RREF_OHMS 改成 4300.0f、PT100_R0_OHMS 改成 1000.0f。
 * 三线制时模块背面要把 3-Wire 焊盘短接，并把下面的 MAX31865_WIRE_COUNT 设为 3。
 */
#define MAX31865_WIRE_COUNT 3      /* 2 = 两线制，3 = 三线制 */
#define MAX31865_RREF_OHMS 430.0f  /* 参考电阻，PT100 用 430 Ω，PT1000 用 4.3 kΩ */
#define MAX31865_FILTER_60HZ 0     /* 1 = 60 Hz 陷波，0 = 50 Hz 陷波（国内用 0） */
#define PT100_R0_OHMS 100.0f       /* PT100 在 0 °C 时的阻值 */

/* 测温量程：超焊盘传感器规格 -70~+260 °C，也用作故障阈值和合理性判断。 */
#define RTD_MIN_C (-70)
#define RTD_MAX_C 260

/* 采样周期（毫秒）。500 ms 兼顾响应速度与 RTD 自热。 */
#define MAX31865_SAMPLE_PERIOD_MS 500

/*
 * 串口调试：USART1，PA9 = TX 接 USB-TTL 的 RXD，115200 8N1，GND 共地。
 * 会把每次 MAX31865 初始化和采样结果打到串口上，排查完可改成 0。
 */
#define DEBUG_UART_ENABLE 1
#define DEBUG_UART_BAUDRATE 115200U

/* 运行计时上限 20 分钟；连续 1 s 达到目标温度即判定“到达”。 */
#define RUN_TIMER_MAX_SECONDS 1200U
#define TARGET_REACH_HOLD_MS 1000U

/*
 * 加热片：PB1（PT_IO）经 PC817 光耦驱动 SM4184 低边 MOS，高电平导通。
 * 每个 HEATER_PWM_WINDOW_MS 窗口内按占空比通断，PID 输出 0–100 %。
 *
 * 三个 PID 参数的单位：
 *   KP  %/°C        比例：离目标每差 1 °C 给多少百分比
 *   KI  %/(°C·s)    积分：误差随时间的累积，用来消除稳态偏差
 *   KD  %·s/°C      微分：抑制温度变化过快，减小超调
 * 整定方法见 README 的“加热控制与 PID”一节。
 */
#define HEATER_PWM_WINDOW_MS 1000U
#define HEATER_PID_KP 3.0f
#define HEATER_PID_KI 0.03f
#define HEATER_PID_KD 8.0f
#define HEATER_PID_D_ALPHA 0.3f /* 微分一阶低通系数，越小越平滑 */

/* 安全限制：比目标高 25 °C 或超过 280 °C 立即关断。 */
#define HEATER_OVERSHOOT_CUT_C 25
#define HEATER_MAX_TEMP_C 280

#endif
