#include <stdint.h>

#include "stm32f10x.h"

/*
 * 系统时钟：HSE 8 MHz -> PLL x9 = 72 MHz。
 *   AHB  = 72 MHz
 *   APB2 = 72 MHz（SPI1、GPIO 所在总线）
 *   APB1 = 36 MHz（F103 的 APB1 上限就是 36 MHz，所以要二分频）
 *
 * 72 MHz 时 Flash 需要 2 个等待周期，必须在切换时钟之前设置好。
 * 如果板上没有 8 MHz 晶振或晶振不起振，则保持复位默认的 HSI 8 MHz，
 * 固件仍能运行（只是外设速度按比例变慢），不会卡死在时钟初始化里。
 */
#define SYSTEM_CLOCK_HSE_HZ 8000000U
#define SYSTEM_CLOCK_PLL_HZ 72000000U
#define SYSTEM_CLOCK_HSI_HZ 8000000U

/* HSE 起振等待的轮询次数，足够覆盖晶振的毫秒级启动时间。
   注意不要用 HSE_STARTUP_TIMEOUT 这个名字，stm32f10x.h 里已经有一个。 */
#define SYSTEM_CLOCK_HSE_TIMEOUT 0x2000U

uint32_t SystemCoreClock = SYSTEM_CLOCK_HSI_HZ;

static uint32_t configured_clock = SYSTEM_CLOCK_HSI_HZ;

static uint32_t system_clock_configure(void)
{
    uint32_t timeout;
    uint32_t cfgr;

    /* 复位后本来就跑 HSI，这里只做确认。 */
    RCC->CR |= RCC_CR_HSION;
    while ((RCC->CR & RCC_CR_HSIRDY) == 0U) {
    }

    RCC->CR |= RCC_CR_HSEON;
    timeout = SYSTEM_CLOCK_HSE_TIMEOUT;
    while ((RCC->CR & RCC_CR_HSERDY) == 0U) {
        if (--timeout == 0U) {
            RCC->CR &= ~RCC_CR_HSEON;
            return SYSTEM_CLOCK_HSI_HZ;
        }
    }

    /* 先加等待周期，再提频，否则 72 MHz 下取指会出错。 */
    FLASH->ACR = (FLASH->ACR & ~(uint32_t)FLASH_ACR_LATENCY) |
                 (uint32_t)FLASH_ACR_LATENCY_2 | (uint32_t)FLASH_ACR_PRFTBE;

    /* AHB=/1、APB2=/1、APB1=/2；PLL 取自 HSE 不分频，倍频 9。 */
    cfgr = RCC->CFGR & ~(RCC_CFGR_HPRE | RCC_CFGR_PPRE1 | RCC_CFGR_PPRE2 | RCC_CFGR_PLLSRC |
                         RCC_CFGR_PLLXTPRE | RCC_CFGR_PLLMULL);
    cfgr |= RCC_CFGR_PPRE1_DIV2 | RCC_CFGR_PLLSRC | RCC_CFGR_PLLMULL9;
    RCC->CFGR = cfgr;

    RCC->CR |= RCC_CR_PLLON;
    while ((RCC->CR & RCC_CR_PLLRDY) == 0U) {
    }

    RCC->CFGR = (RCC->CFGR & ~RCC_CFGR_SW) | RCC_CFGR_SW_PLL;
    while ((RCC->CFGR & RCC_CFGR_SWS) != RCC_CFGR_SWS_PLL) {
    }

    return SYSTEM_CLOCK_PLL_HZ;
}

void SystemInit(void)
{
    configured_clock = system_clock_configure();
    SystemCoreClock = configured_clock;
}

void SystemCoreClockUpdate(void)
{
    SystemCoreClock = configured_clock;
}
