#ifndef APP_CONFIG_H
#define APP_CONFIG_H

#define OLED_I2C_ADDRESS 0x3CU
#define EC11_REVERSE_DIRECTION 0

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
#define MAX31865_WIRE_COUNT 3
#define MAX31865_RREF_OHMS 430.0f
#define MAX31865_FILTER_60HZ 0
#define PT100_R0_OHMS 100.0f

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

#endif
