/*
 * max31865.c —— MAX31865 双线/三线 PT100 驱动
 *
 * 硬件连接（SPI1）：
 *   PA5 = SCLK、PA6 = MISO（上拉）、PA7 = MOSI、PA4 = 片选（低有效）
 *   参考电阻 RREF = 430 Ω（PT100），三线制时模块上的 3-Wire 跳线要短接。
 *
 * MAX31865 是一个“比例式”ADC：它把 Rrtd 和 RREF 的比值变成 15 位码值，
 *   码值 = 32768 × Rrtd / RREF
 * 所以阻值 = RREF × 码值 / 32768；再用 Callendar-Van Dusen 公式换成温度。
 *
 * 采样流程（非阻塞，三阶段状态机）：
 *   IDLE    → 到时间后：清故障 + 开 VBIAS，进入 BIAS
 *   BIAS    → 等 10 ms 让偏置建立，然后置 1SHOT 启动单次转换
 *   CONVERT → 等 72 ms（覆盖 50/60 Hz 陷波的最长转换时间），
 *             读 RTD 寄存器、判故障、换算温度、关偏置，回到 IDLE
 */

#include "max31865.h"

#include "app_config.h"
#include "board.h"
#include "debug.h"

/* 寄存器地址；写操作需要把地址或上 0x80。 */
#define MAX31865_REG_CONFIG 0x00U
#define MAX31865_REG_RTD_MSB 0x01U
#define MAX31865_REG_HIGH_FAULT_MSB 0x03U
#define MAX31865_REG_LOW_FAULT_MSB 0x05U
#define MAX31865_REG_FAULT_STATUS 0x07U

#define MAX31865_WRITE_FLAG 0x80U

/* CONFIG 寄存器位定义。 */
#define MAX31865_CONFIG_FILTER_60HZ 0x01U
#define MAX31865_CONFIG_FAULT_CLEAR 0x02U
#define MAX31865_CONFIG_3WIRE 0x10U
#define MAX31865_CONFIG_ONE_SHOT 0x20U
#define MAX31865_CONFIG_VBIAS 0x80U

/*
 * FAULT STATUS 寄存器位。
 * 0x80/0x40 是 RTD 上下限阈值位——部分兼容模块的阈值寄存器写不进去，
 * 会一直锁存，所以本驱动只用“输入级故障”判无效，上下限用自身窗口判断。
 */
#define MAX31865_FAULT_RTD_HIGH 0x80U
#define MAX31865_FAULT_RTD_LOW 0x40U
#define MAX31865_FAULT_INPUT_MASK 0x3CU /* REFIN± / RTDIN− / 过欠压 */

/* 偏置建立 10 ms；单次转换最长 66 ms（60 Hz 陷波），留 72 ms 余量。 */
#define MAX31865_BIAS_SETTLE_MS 10U
#define MAX31865_CONVERSION_MS 72U

/*
 * 故障阈值比量程两端各多留 5 °C：传感器正好处在量程端点上时，
 * 一个 LSB 的噪声就会越过阈值，留出余量后不会反复报错。
 */
#define MAX31865_LIMIT_MARGIN_C 5.0f

/* PT100 的 Callendar-Van Dusen 系数（IEC 60751）。 */
#define PT100_CVD_A 3.9083e-3f
#define PT100_CVD_B -5.775e-7f
#define PT100_CVD_C -4.183e-12f

/* 采样状态机的三个阶段。 */
typedef enum {
    MAX31865_PHASE_IDLE = 0, /* 空闲，等下一次采样时间 */
    MAX31865_PHASE_BIAS,     /* 偏置建立中 */
    MAX31865_PHASE_CONVERT   /* 转换中，等结果 */
} Max31865Phase;

static bool chip_present;   /* 初始化成功后置 true */
static uint8_t config_base; /* 基础配置字（3 线 / 滤波），后面按位叠加 */
static uint16_t low_code;   /* 量程下限对应的码值 */
static uint16_t high_code;  /* 量程上限对应的码值 */

static Max31865Phase phase;
static uint32_t phase_started_ms;
static uint32_t next_sample_ms;

static Max31865Sample pending;
static bool sample_ready;

/* 片选线经过 10 kΩ 串阻，边沿较缓，两次字节之间留几微秒。 */
#define MAX31865_CS_SETTLE_US 2U

/* ---------- 寄存器读写（底层 SPI 事务） ---------- */

/* 读一个 8 位寄存器：发地址（读操作地址最高位为 0），再发 0xFF 收回数据。 */
static uint8_t max31865_read_register(uint8_t address)
{
    uint8_t value;

    board_spi1_select(true);
    board_delay_us(MAX31865_CS_SETTLE_US);
    (void)board_spi1_transfer(address);
    value = board_spi1_transfer(0xFFU);
    board_spi1_select(false);
    board_delay_us(MAX31865_CS_SETTLE_US);
    return value;
}

/* 连续读多个寄存器（芯片内部自动递增地址），用于一次读 RTD 的 MSB+LSB。 */
static void max31865_read_registers(uint8_t address, uint8_t *buffer, uint8_t length)
{
    board_spi1_select(true);
    board_delay_us(MAX31865_CS_SETTLE_US);
    (void)board_spi1_transfer(address);
    for (uint8_t index = 0; index < length; ++index) {
        buffer[index] = board_spi1_transfer(0xFFU);
    }
    board_spi1_select(false);
    board_delay_us(MAX31865_CS_SETTLE_US);
}

/* 写一个 8 位寄存器：地址最高位置 1 表示写。 */
static void max31865_write_register(uint8_t address, uint8_t value)
{
    board_spi1_select(true);
    board_delay_us(MAX31865_CS_SETTLE_US);
    (void)board_spi1_transfer((uint8_t)(address | MAX31865_WRITE_FLAG));
    (void)board_spi1_transfer(value);
    board_spi1_select(false);
    board_delay_us(MAX31865_CS_SETTLE_US);
}

/* 写一个 16 位故障阈值（MSB 在前，芯片自动写到下一个地址）。 */
static void max31865_write_threshold(uint8_t address, uint16_t code)
{
    board_spi1_select(true);
    board_delay_us(MAX31865_CS_SETTLE_US);
    (void)board_spi1_transfer((uint8_t)(address | MAX31865_WRITE_FLAG));
    (void)board_spi1_transfer((uint8_t)(code >> 8U));
    (void)board_spi1_transfer((uint8_t)(code & 0xFFU));
    board_spi1_select(false);
    board_delay_us(MAX31865_CS_SETTLE_US);
}

/* ---------- 阻值 / 码值 / 温度换算 ---------- */

/* 正向 Callendar-Van Dusen：给定温度求阻值（用来算量程对应的码值）。 */
static float max31865_resistance_of_celsius(float celsius)
{
    float squared = celsius * celsius;

    return PT100_R0_OHMS *
           (1.0f + PT100_CVD_A * celsius + PT100_CVD_B * squared +
            PT100_CVD_C * (celsius - 100.0f) * squared * celsius);
}

/* 阻值换算成 15 位 ADC 码值，用于设置上下限阈值。 */
static uint16_t max31865_code_of_ohms(float ohms)
{
    float code = 32768.0f * ohms / MAX31865_RREF_OHMS;

    if (code < 0.0f) {
        return 0U;
    }
    if (code > 32767.0f) {
        return 32767U;
    }
    return (uint16_t)(code + 0.5f);
}

/*
 * 15 位码值 -> 阻值。MAX31865 是比例式 ADC，码值本身就是 Rrtd/RREF。
 */
static float max31865_resistance_of_raw(uint16_t raw)
{
    return MAX31865_RREF_OHMS * (float)raw / 32768.0f;
}

/*
 * 阻值 -> 摄氏度。用牛顿迭代直接解 Callendar-Van Dusen 方程，
 * 不依赖 libm 的 sqrt，链接参数无需改动。零点附近线性初值已很接近，
 * 实测六次迭代在 -70~260 °C 内的误差小于 0.02 °C（约 1 LSB）。
 */
static float max31865_celsius_of_resistance(float resistance)
{
    float celsius = (resistance / PT100_R0_OHMS - 1.0f) / PT100_CVD_A;

    for (uint8_t iteration = 0; iteration < 6U; ++iteration) {
        float squared = celsius * celsius;
        float cubed = squared * celsius;
        float modelled = max31865_resistance_of_celsius(celsius);
        float slope = PT100_R0_OHMS *
                      (PT100_CVD_A + 2.0f * PT100_CVD_B * celsius +
                       PT100_CVD_C * (4.0f * cubed - 300.0f * squared));

        celsius -= (modelled - resistance) / slope;
    }
    return celsius;
}

/*  float 温度 -> 0.1 °C 整数，并限幅到 int16 的安全范围。 */
static int16_t max31865_tenths_of_celsius(float celsius)
{
    int32_t tenths = (int32_t)(celsius * 10.0f + (celsius >= 0.0f ? 0.5f : -0.5f));

    if (tenths < -999) {
        tenths = -999;
    } else if (tenths > 9999) {
        tenths = 9999;
    }
    return (int16_t)tenths;
}

/* 把一次采样打到串口：rtd 是 16 位原始寄存器值（bit0 为故障标志）。 */
static void max31865_report_sample(uint16_t rtd_raw, const Max31865Sample *sample,
                                   float resistance)
{
    debug_text("[rd] rtd=0x");
    debug_hex(rtd_raw, 4U);
    debug_text(" code=");
    debug_u32((uint32_t)rtd_raw >> 1U);
    debug_text(" f=");
    debug_hex(sample->fault, 2U);
    if (sample->valid) {
        debug_text(" R=");
        debug_fixed((int32_t)(resistance * 10.0f + 0.5f), 1U);
        debug_text(" T=");
        debug_fixed(sample->tenths_c, 1U);
    } else {
        debug_text(" invalid");
    }
    debug_end_line();
}

#if DEBUG_UART_ENABLE
/* ---------- 上板排查用的探针（只在调试版本里编译） ---------- */

/* 毫秒忙等，仅用于初始化阶段的探针。 */
static void max31865_wait_ms(uint32_t milliseconds)
{
    uint32_t started = board_millis();

    while ((uint32_t)(board_millis() - started) < milliseconds) {
    }
}

/*
 * 按指定 CONFIG 采一次样并打印结果，用来区分“接线/模式问题”和“芯片问题”。
 * cfg= 是转换结束后回读的配置字：
 *   - 0x90 / 0x80：1SHOT 已自动清零，说明转换确实跑完了；
 *   - 0xB0 / 0xA0：1SHOT 还在，说明转换没完成（时序问题）。
 */
static void max31865_probe(const char *label, uint8_t config)
{
    uint8_t bytes[2];
    uint8_t fault;
    uint8_t config_after;
    uint16_t rtd_raw;
    uint16_t code;

    max31865_write_register(MAX31865_REG_CONFIG, (uint8_t)(config | MAX31865_CONFIG_VBIAS));
    max31865_wait_ms(MAX31865_BIAS_SETTLE_MS);
    max31865_write_register(MAX31865_REG_CONFIG,
                            (uint8_t)(config | MAX31865_CONFIG_VBIAS | MAX31865_CONFIG_ONE_SHOT));
    max31865_wait_ms(MAX31865_CONVERSION_MS);
    config_after = max31865_read_register(MAX31865_REG_CONFIG);
    max31865_read_registers(MAX31865_REG_RTD_MSB, bytes, 2U);
    rtd_raw = (uint16_t)(((uint16_t)bytes[0] << 8U) | (uint16_t)bytes[1]);
    code = (uint16_t)(rtd_raw >> 1U);
    fault = 0U;
    if ((rtd_raw & 0x0001U) != 0U) {
        fault = max31865_read_register(MAX31865_REG_FAULT_STATUS);
    }
    max31865_write_register(MAX31865_REG_CONFIG, config);

    debug_text("[probe] ");
    debug_text(label);
    debug_text(" code=");
    debug_u32(code);
    debug_text(" R=");
    debug_fixed((int32_t)(max31865_resistance_of_raw(code) * 10.0f + 0.5f), 1U);
    debug_text(" f=");
    debug_hex(fault, 2U);
    debug_text(" cfg=");
    debug_hex(config_after, 2U);
    debug_end_line();
}
#endif

/* ---------- 对外接口 ---------- */

/*
 * 初始化：
 *   1. 按配置拼出基础配置字（3 线 / 50 或 60 Hz 滤波）；
 *   2. 写入并回读，回读一致才认为 SPI 通路正常；
 *   3. 写入量程对应的上下限阈值；
 *   4. （调试版）回读阈值、分别按 3 线/2 线各采一次样；
 *   5. 清一次故障锁存，允许开始采样。
 */
bool max31865_init(void)
{
    uint8_t readback;

    chip_present = false;
    sample_ready = false;
    phase = MAX31865_PHASE_IDLE;

    config_base = 0U;
#if MAX31865_WIRE_COUNT == 3
    config_base |= MAX31865_CONFIG_3WIRE;
#endif
#if MAX31865_FILTER_60HZ
    config_base |= MAX31865_CONFIG_FILTER_60HZ;
#endif

    /* 先写入基础配置，再回读确认 SPI 通路正常（芯片不在时读到 0x00 或 0xFF）。 */
    max31865_write_register(MAX31865_REG_CONFIG, config_base);
    readback = max31865_read_register(MAX31865_REG_CONFIG);
    debug_text("[init] cfg=0x");
    debug_hex(readback, 2U);
    if (readback != config_base) {
        debug_text(" FAIL (SPI 无应答)");
        debug_end_line();
        return false;
    }

    /* 上下限按传感器量程设置，越界时芯片置 RTD_HIGH / RTD_LOW 故障位。 */
    low_code = max31865_code_of_ohms(
        max31865_resistance_of_celsius((float)RTD_MIN_C - MAX31865_LIMIT_MARGIN_C));
    high_code = max31865_code_of_ohms(
        max31865_resistance_of_celsius((float)RTD_MAX_C + MAX31865_LIMIT_MARGIN_C));
    max31865_write_threshold(MAX31865_REG_HIGH_FAULT_MSB, high_code);
    max31865_write_threshold(MAX31865_REG_LOW_FAULT_MSB, low_code);

    debug_text(" ok lo=");
    debug_u32(low_code);
    debug_text(" hi=");
    debug_u32(high_code);
    debug_end_line();

#if DEBUG_UART_ENABLE
    {
        uint8_t threshold_readback[2];

        /* 回读阈值寄存器：能写进去的芯片这里应得到 hi/lo 两个值。 */
        max31865_read_registers(MAX31865_REG_HIGH_FAULT_MSB, threshold_readback, 2U);
        debug_text("[init] thr_hi=");
        debug_u32(((uint32_t)threshold_readback[0] << 8U) | threshold_readback[1]);
        max31865_read_registers(MAX31865_REG_LOW_FAULT_MSB, threshold_readback, 2U);
        debug_text(" thr_lo=");
        debug_u32(((uint32_t)threshold_readback[0] << 8U) | threshold_readback[1]);
        debug_end_line();
    }
#endif

#if DEBUG_UART_ENABLE
    /* 调试期把 2 线/3 线各采一次，用来看前端实际接成了哪种。 */
    max31865_probe("3wire", config_base);
    max31865_probe("2wire", (uint8_t)(config_base & (uint8_t)~MAX31865_CONFIG_3WIRE));
#endif

    /* 清一次故障状态，避免上电残留。 */
    max31865_write_register(MAX31865_REG_CONFIG,
                            (uint8_t)(config_base | MAX31865_CONFIG_FAULT_CLEAR));

    chip_present = true;
    next_sample_ms = board_millis();
    return true;
}

/*
 * 采样状态机，每轮主循环调用一次（非阻塞）。
 * now_ms 用 board_millis() 的毫秒计数，比较时都用无符号差值，能自然处理回绕。
 */
void max31865_poll(uint32_t now_ms)
{
    if (!chip_present) {
        return;
    }

    switch (phase) {
    case MAX31865_PHASE_IDLE:
        if ((int32_t)(now_ms - next_sample_ms) >= 0) {
            /* 先清故障锁存再开偏置，避免上一次的故障位带进本次转换。 */
            max31865_write_register(MAX31865_REG_CONFIG,
                                    (uint8_t)(config_base | MAX31865_CONFIG_VBIAS |
                                              MAX31865_CONFIG_FAULT_CLEAR));
            phase = MAX31865_PHASE_BIAS;
            phase_started_ms = now_ms;
        }
        break;

    case MAX31865_PHASE_BIAS:
        if ((uint32_t)(now_ms - phase_started_ms) >= MAX31865_BIAS_SETTLE_MS) {
            /* 偏置稳定后启动单次转换（1SHOT 转换完成会自动清零）。 */
            max31865_write_register(MAX31865_REG_CONFIG,
                                    (uint8_t)(config_base | MAX31865_CONFIG_VBIAS |
                                              MAX31865_CONFIG_ONE_SHOT));
            phase = MAX31865_PHASE_CONVERT;
            phase_started_ms = now_ms;
        }
        break;

    case MAX31865_PHASE_CONVERT:
        if ((uint32_t)(now_ms - phase_started_ms) >= MAX31865_CONVERSION_MS) {
            uint8_t raw_bytes[2];
            uint16_t rtd_raw;
            uint32_t raw;
            float resistance = 0.0f;
            bool faulted;

            max31865_read_registers(MAX31865_REG_RTD_MSB, raw_bytes, 2U);
            rtd_raw = (uint16_t)(((uint16_t)raw_bytes[0] << 8U) | (uint16_t)raw_bytes[1]);
            raw = rtd_raw;
            /* RTD LSB 的最低位是故障标志，其余 15 位才是 ADC 结果。 */
            faulted = (raw & 0x0001U) != 0U;

            pending.tenths_c = 0;
            pending.fault = 0U;
            pending.valid = false;
            if (faulted) {
                pending.fault = max31865_read_register(MAX31865_REG_FAULT_STATUS);
            }

            /*
             * 转换结束就关偏置：RTD 电流只在转换期间流过，减少自热。
             * 顺带清一次故障锁存，否则一次瞬态故障会让后续读数一直挂在故障位上。
             */
            max31865_write_register(MAX31865_REG_CONFIG,
                                    (uint8_t)(config_base |
                                              (faulted ? MAX31865_CONFIG_FAULT_CLEAR : 0U)));

            /*
             * 只把输入级故障（REFIN±、RTDIN−、过/欠压）当作无效。
             * 上下限阈值位不作为判据：部分模块的阈值寄存器写不进去，
             * 会一直锁存 0x80/0x40；这里改用 raw 与本代码的 low/high 窗口比较，
             * 开路/短路仍然会被拦下（raw 超出窗口）。
             */
            if ((pending.fault & MAX31865_FAULT_INPUT_MASK) == 0U) {
                raw >>= 1U;
                if (raw >= (uint32_t)low_code && raw <= (uint32_t)high_code) {
                    resistance = max31865_resistance_of_raw((uint16_t)raw);
                    pending.tenths_c =
                        max31865_tenths_of_celsius(max31865_celsius_of_resistance(resistance));
                    pending.valid = true;
                }
            }

            max31865_report_sample(rtd_raw, &pending, resistance);

            sample_ready = true;
            phase = MAX31865_PHASE_IDLE;
            next_sample_ms = now_ms + MAX31865_SAMPLE_PERIOD_MS;
        }
        break;

    default:
        /* 状态异常时回到空闲，下一轮重新开始。 */
        phase = MAX31865_PHASE_IDLE;
        break;
    }
}

/* 取走一次采样结果：没有新结果返回 false；sample 传 0 表示只清标志。 */
bool max31865_take_sample(Max31865Sample *sample)
{
    if (!sample_ready) {
        return false;
    }
    sample_ready = false;
    if (sample != 0) {
        *sample = pending;
    }
    return true;
}
