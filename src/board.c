/*
 * board.c —— 板级底层驱动
 *
 * 这个文件只做“贴硬件”的事情：GPIO、SysTick、OLED 的软件 I²C 位操作、
 * MAX31865 的 SPI1 收发、USART1 调试串口，以及呼吸灯/蜂鸣器/加热片
 * 这三个开关量的引脚控制。上层（ui_logic / oled / max31865 / heater）
 * 都只调用这里暴露的函数，不直接碰寄存器。
 *
 * 引脚分配（与原理图 v1 一致）：
 *   PA0 / PA1   EC11 编码器 A/B 相    上拉输入
 *   PA8         EC11 按键              上拉输入，按下为低
 *   PA4         MAX31865 片选          普通 GPIO，低电平选中
 *   PA5 / PA6 / PA7   SPI1 SCK / MISO / MOSI
 *   PA9 / PA10  USART1 TX / RX         只发不收
 *   PB1         加热片 MOS 控制 PT_IO  高电平导通
 *   PB3 / PB4   OLED 软件 I²C SDA / SCL
 *   PB8         蜂鸣器 BEEP            高电平响
 *   PB12        呼吸灯 BRE_LED         低电平亮
 */

#include "board.h"

#include "stm32f10x.h"

/*
 * PB3/PB4 驱动 OLED 的软件 I²C。板上没有外部上拉，因此两根线采用准双向
 * 方式：高电平靠内部上拉释放（引脚切为浮空输入再切为上拉输入），低电平
 * 推挽拉低。这样总线对外仍是开漏特性，读 ACK 时不会与屏幕输出对顶。
 */
#define I2C_SCL_PIN 4U
#define I2C_SDA_PIN 3U

/* STM32F1 的 GPIO 配置码：CNF[1:0] + MODE[1:0]，每个引脚占 CRL/CRH 的 4 位。 */
#define GPIO_MODE_INPUT_FLOAT 0x4U   /* 浮空输入：0100 */
#define GPIO_MODE_INPUT_PULLUP 0x8U  /* 上拉/下拉输入：1000，ODR 选上拉还是下拉 */
#define GPIO_MODE_OUTPUT_PP_2MHZ 0x2U /* 推挽输出 2 MHz：0010 */

/*
 * 下面两个忙等常数都以 8 MHz 为基准标定，实际循环次数按 SystemCoreClock
 * 缩放：72 MHz 时是 9 倍，退回 8 MHz 时仍是 1 倍。
 */
#define CORE_CLOCK_BASELINE 8000000U

/* 约 10 us，对应 50 kHz 左右的位速率。 */
#define I2C_HALF_DELAY_LOOPS 12U

/*
 * SPI1 接 MAX31865：PA5=SCK、PA7=MOSI 复用推挽，PA6=MISO 上拉输入，
 * PA4 作为普通 GPIO 片选（NSS 由软件控制，对应原理图 31865_CS）。
 * APB2 = 72 MHz，分频 256 得到约 281 kHz。
 */
#define SPI_CS_PIN 4U

/* 毫秒计数，只在 SysTick 中断里自增，读的时候 32 位读取本身是原子的。 */
static volatile uint32_t elapsed_ms;

/* 忙等循环的缩放系数，在 board_init() 里按实际主频算一次。 */
static uint32_t core_clock_scale = 1U;

/* 改 PB3/PB4 的 CRL 配置位：pin=3/4，mode 用上面的 GPIO_MODE_xxx。 */
static void i2c_pin_set_mode(uint8_t pin, uint32_t mode)
{
    uint32_t shift = (uint32_t)pin * 4U;
    uint32_t crl = GPIOB->CRL;

    crl = (crl & ~(0xFU << shift)) | (mode << shift);
    GPIOB->CRL = crl;
}

/*
 * 把 I²C 线拉低：先写 ODR=0，再切成推挽输出。
 * 顺序很重要——先设锁存再改方向，切换瞬间不会产生毛刺。
 */
static void i2c_pin_low(uint8_t pin)
{
    GPIOB->BSRR = 1UL << (pin + 16U); /* BSRR 高 16 位写 1 = 复位对应 ODR 位 */
    i2c_pin_set_mode(pin, GPIO_MODE_OUTPUT_PP_2MHZ);
}

/*
 * 释放 I²C 线（交给上拉变高）：浮空 → 写 ODR=1 → 上拉输入。
 * 中间先切浮空是为了先关掉输出驱动，再选上拉，避免与从机对顶。
 */
static void i2c_pin_release(uint8_t pin)
{
    i2c_pin_set_mode(pin, GPIO_MODE_INPUT_FLOAT);
    GPIOB->BSRR = 1UL << pin;
    i2c_pin_set_mode(pin, GPIO_MODE_INPUT_PULLUP);
}

/* GPIO 配置码：推挽输出 50 MHz、复用推挽输出 50 MHz。 */
#define GPIO_MODE_OUTPUT_PP_50MHZ 0x3U
#define GPIO_MODE_AF_PP_50MHZ 0xBU

/* PA0~PA7 由 CRL 管，PA8~PA15 由 CRH 管，每 4 位一个引脚。 */
static void gpioa_set_pin_mode(uint8_t pin, uint32_t mode)
{
    uint32_t shift = ((uint32_t)pin & 7U) * 4U;

    if (pin < 8U) {
        uint32_t crl = GPIOA->CRL;

        GPIOA->CRL = (crl & ~(0xFU << shift)) | (mode << shift);
    } else {
        uint32_t crh = GPIOA->CRH;

        GPIOA->CRH = (crh & ~(0xFU << shift)) | (mode << shift);
    }
}

/* SPI1 初始化：主机、模式 1、8 位、约 281 kHz，片选由 PA4 软件控制。 */
static void board_spi1_init(void)
{
    RCC->APB2ENR |= RCC_APB2ENR_SPI1EN;

    gpioa_set_pin_mode(SPI_CS_PIN, GPIO_MODE_OUTPUT_PP_50MHZ);
    gpioa_set_pin_mode(5U, GPIO_MODE_AF_PP_50MHZ);
    gpioa_set_pin_mode(6U, GPIO_MODE_INPUT_PULLUP);
    gpioa_set_pin_mode(7U, GPIO_MODE_AF_PP_50MHZ);
    /* 片选默认拉高（未选中），MISO 上拉使芯片缺席时读到 0xFF 而不是随机值。 */
    GPIOA->BSRR = (1U << SPI_CS_PIN) | (1U << 6U);

    /*
     * 主机、8 位、模式 1（CPOL=0/CPHA=1，MAX31865 只支持 CPHA=1）、
     * fPCLK/256：72 MHz 下约 281 kHz，退回 8 MHz 时约 31 kHz。
     * SSM/SSI 置位以避免 NSS 引脚电平触发 MODF，片选完全由 PA4 软件控制。
     * 降速是因为 SPI 线上串了 10 kΩ + 1N4148。
     */
    SPI1->CR1 = (uint16_t)(SPI_CR1_MSTR | SPI_CR1_SSM | SPI_CR1_SSI | SPI_CR1_CPHA |
                           SPI_CR1_BR_0 | SPI_CR1_BR_1 | SPI_CR1_BR_2);
    SPI1->CR1 |= SPI_CR1_SPE;
}

/*
 * USART1 只用于调试打印：PA9 = TX（复用推挽），PA10 = RX（不接收，浮空输入）。
 * 波特率按 SystemCoreClock 现算，所以 72 MHz 正常跑或退回 8 MHz 都能对得上。
 */
void board_usart1_init(uint32_t baud_rate)
{
    RCC->APB2ENR |= RCC_APB2ENR_USART1EN;

    gpioa_set_pin_mode(9U, GPIO_MODE_AF_PP_50MHZ);
    gpioa_set_pin_mode(10U, GPIO_MODE_INPUT_FLOAT);

    USART1->CR1 = 0U;
    USART1->BRR = (uint16_t)((SystemCoreClock + baud_rate / 2U) / baud_rate);
    USART1->CR1 = USART_CR1_TE | USART_CR1_UE;
}

/* 阻塞式发送一段字符串，只在主循环里调用（不要在中断里用）。 */
void board_usart1_write(const char *data, uint16_t length)
{
    for (uint16_t index = 0; index < length; ++index) {
        while ((USART1->SR & USART_SR_TXE) == 0U) {
        }
        USART1->DR = (uint8_t)data[index];
    }
}

/*
 * 板级初始化总入口，在 main() 最前面调用：
 * 时钟缩放系数 → 打开 GPIO 时钟 → 关 JTAG 保留 SWD → 各引脚默认电平 → SPI1。
 */
void board_init(void)
{
    /* 忙等循环按主频缩放，软件 I²C 的位速率因此不随主频变化。 */
    core_clock_scale = SystemCoreClock / CORE_CLOCK_BASELINE;
    if (core_clock_scale == 0U) {
        core_clock_scale = 1U;
    }

    RCC->APB2ENR |= RCC_APB2ENR_AFIOEN | RCC_APB2ENR_IOPAEN | RCC_APB2ENR_IOPBEN;

    /*
     * 关掉 JTAG、只保留 SWD，把 PB3/PB4 让给 OLED 的软件 I²C。
     * SWJ_CFG = 010 时 PA13/PA14（SWDIO/SWCLK）仍然可用，下载调试不受影响。
     */
    AFIO->MAPR = (AFIO->MAPR & ~AFIO_MAPR_SWJ_CFG) | AFIO_MAPR_SWJ_CFG_JTAGDISABLE;

    /* PA0/PA1 为 EC11 的 A/B 相，PA8 为按键，均内部上拉。 */
    GPIOA->CRL = (GPIOA->CRL & ~0xFFU) | 0x88U;
    GPIOA->CRH = (GPIOA->CRH & ~0xFU) | 0x8U;
    GPIOA->BSRR = (1U << 0U) | (1U << 1U) | (1U << 8U);

    /* PB3/PB4 先置为上拉输入，即总线空闲高电平。 */
    GPIOB->CRL = (GPIOB->CRL & ~0xFF000U) | 0x88000U;
    GPIOB->BSRR = (1U << 3U) | (1U << 4U);

    /* PB1 = 加热片 MOS 控制（PT_IO），高电平导通；上电先关断再切成推挽输出。 */
    GPIOB->BRR = 1U << 1U;
    GPIOB->CRL = (GPIOB->CRL & ~0xF0U) | 0x20U;

    /* PB8 = 蜂鸣器（高电平响），PB12 = 呼吸灯（低电平亮）。
       先把输出锁存设成“都关闭”，再切成推挽输出，避免上电瞬间响一声/闪一下。 */
    GPIOB->BRR = 1U << 8U;
    GPIOB->BSRR = 1U << 12U;
    GPIOB->CRH = (GPIOB->CRH & ~((0xFU << 0U) | (0xFU << 16U))) |
                 (0x2U << 0U) | (0x2U << 16U);

    board_spi1_init();
}

/* 配置 SysTick 为 1 ms 中断，之后 elapsed_ms 每毫秒 +1。 */
void board_start_tick(void)
{
    SysTick_Config(SystemCoreClock / 1000U);
}

/* 在 SysTick_Handler 里调用，负责毫秒计时。 */
void board_systick_1ms(void)
{
    ++elapsed_ms;
}

/* 返回开机以来的毫秒数（32 位会回绕，比较时用有符号差值）。 */
uint32_t board_millis(void)
{
    return elapsed_ms;
}

/* 读 EC11 的 A/B 两相，bit0=A、bit1=B，正交解码在 ui_logic.c 里做。 */
uint8_t board_encoder_phase(void)
{
    return (uint8_t)(GPIOA->IDR & 3U);
}

/* 按键按下为低电平（外部 10 kΩ 上拉 + 内部上拉）。 */
bool board_key_down(void)
{
    return (GPIOA->IDR & (1U << 8U)) == 0U;
}

/* 软件 I²C：SCL 电平控制。 */
void board_i2c_scl(bool high)
{
    if (high) {
        i2c_pin_release(I2C_SCL_PIN);
    } else {
        i2c_pin_low(I2C_SCL_PIN);
    }
}

/* 软件 I²C：SDA 电平控制。 */
void board_i2c_sda(bool high)
{
    if (high) {
        i2c_pin_release(I2C_SDA_PIN);
    } else {
        i2c_pin_low(I2C_SDA_PIN);
    }
}

/* 读 SDA：释放（输入上拉）状态下读 IDR，用来判 ACK 和数据位。 */
bool board_i2c_sda_read(void)
{
    return (GPIOB->IDR & (1U << I2C_SDA_PIN)) != 0U;
}

/* I²C 半位延时，对应约 50 kHz。 */
void board_i2c_half_delay(void)
{
    uint32_t loops = I2C_HALF_DELAY_LOOPS * core_clock_scale;

    for (volatile uint32_t delay_count = 0; delay_count < loops; ++delay_count) {
        __NOP();
    }
}

/* 片选：拉低选中；释放前先等 BSY 清零，保证最后一个字节移完。 */
void board_spi1_select(bool active)
{
    if (active) {
        GPIOA->BRR = 1U << SPI_CS_PIN;
    } else {
        /* 等最后一个时钟移完再抬片选，避免截断字节。 */
        while ((SPI1->SR & SPI_SR_BSY) != 0U) {
        }
        GPIOA->BSRR = 1U << SPI_CS_PIN;
    }
}

/* 全双工交换一个字节：写 DR 后等 RXNE，再读回同时收到的字节。 */
uint8_t board_spi1_transfer(uint8_t value)
{
    while ((SPI1->SR & SPI_SR_TXE) == 0U) {
    }
    SPI1->DR = value;
    while ((SPI1->SR & SPI_SR_RXNE) == 0U) {
    }
    return (uint8_t)SPI1->DR;
}

/* 微秒级忙等，按主频缩放；用于 MAX31865 片选建立/保持时间。 */
void board_delay_us(uint32_t microseconds)
{
    /*
     * 以 8 MHz 标定：每微秒 4 轮忙等，实际时长比请求值宽裕一些。
     * 按主频缩放后，72 MHz 下的实际时长与原来的 8 MHz 版本一致。
     */
    uint32_t loops = microseconds * 4U * core_clock_scale;

    for (volatile uint32_t delay_count = 0; delay_count < loops; ++delay_count) {
        __NOP();
    }
}

/* 呼吸灯：BRE_LED 经 10 kΩ 接到 3.3 V，引脚拉低点亮。 */
void board_bre_led(bool on)
{
    if (on) {
        GPIOB->BRR = 1U << 12U;
    } else {
        GPIOB->BSRR = 1U << 12U;
    }
}

/* 蜂鸣器：BEEP 高电平经 S9013 驱动有源蜂鸣器。 */
void board_buzzer(bool on)
{
    if (on) {
        GPIOB->BSRR = 1U << 8U;
    } else {
        GPIOB->BRR = 1U << 8U;
    }
}

/* 加热片：PT_IO 高电平经 PC817 拉动 SM4184 栅极，低边 MOS 导通。 */
void board_heater(bool on)
{
    if (on) {
        GPIOB->BSRR = 1U << 1U;
    } else {
        GPIOB->BRR = 1U << 1U;
    }
}
