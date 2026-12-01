/*
 * system_stm32f10x.c —— 系统时钟初始化
 *
 * 目标：把 STM32F103C8 从复位后的 HSI 8 MHz 切到 HSE 8 MHz × PLL9 = 72 MHz。
 *
 * 时钟树：
 *   HSE 8 MHz → PLL ×9 → SYSCLK 72 MHz
 *   AHB  = 72 MHz
 *   APB2 = 72 MHz（SPI1、GPIO、USART1 所在总线）
 *   APB1 = 36 MHz（F103 的 APB1 上限就是 36 MHz，必须二分频）
 *
 * 注意：
 *   - 72 MHz 时 Flash 需要 2 个等待周期，必须在切换时钟“之前”设置；
 *   - 如果板上没有 8 MHz 晶振或晶振不起振，固件保持 HSI 8 MHz 继续运行
 *     （外设按比例变慢，但不会卡死），SysTick 与软件 I²C 会按主频自动缩放。
 */

#include <stdint.h>

#include "stm32f10x.h"

#define SYSTEM_CLOCK_HSE_HZ 8000000U
#define SYSTEM_CLOCK_PLL_HZ 72000000U
#define SYSTEM_CLOCK_HSI_HZ 8000000U

/* HSE 起振等待的轮询次数，足够覆盖晶振的毫秒级启动时间。
   注意不要用 HSE_STARTUP_TIMEOUT 这个名字，stm32f10x.h 里已经有一个。 */
#define SYSTEM_CLOCK_HSE_TIMEOUT 0x2000U

/* 全局系统时钟，SysTick、串口波特率、延时缩放都以它为准。 */
uint32_t SystemCoreClock = SYSTEM_CLOCK_HSI_HZ;

/* 记录实际配置成功的频率（晶振失败时就是 HSI 的 8 MHz）。 */
static uint32_t configured_clock = SYSTEM_CLOCK_HSI_HZ;

/*
 * 执行时钟切换，返回最终频率。
 * 步骤：确认 HSI → 启动 HSE（带超时）→ 设 Flash 等待 → 配 PLL → 切 SYSCLK 到 PLL。
 */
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
            /* 晶振没起来：关掉 HSE，退回 HSI 8 MHz，保证程序还能跑。 */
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

    /* 真正切换系统时钟源到 PLL，并等硬件确认。 */
    RCC->CFGR = (RCC->CFGR & ~RCC_CFGR_SW) | RCC_CFGR_SW_PLL;
    while ((RCC->CFGR & RCC_CFGR_SWS) != RCC_CFGR_SWS_PLL) {
    }

    return SYSTEM_CLOCK_PLL_HZ;
}

/* 启动文件在进 main 之前会调用 SystemInit()。 */
void SystemInit(void)
{
    configured_clock = system_clock_configure();
    SystemCoreClock = configured_clock;
}

/* 需要重新同步 SystemCoreClock 时调用（本工程没有动态改频，一般用不到）。 */
void SystemCoreClockUpdate(void)
{
    SystemCoreClock = configured_clock;
}
