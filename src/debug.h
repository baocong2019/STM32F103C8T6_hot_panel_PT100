#ifndef DEBUG_H
#define DEBUG_H

#include <stdint.h>

#include "app_config.h"

/*
 * 串口调试输出（USART1，PA9 = TX，115200 8N1）。
 * 全部为阻塞发送，只在主循环里调用，不放进中断。
 * DEBUG_UART_ENABLE 置 0 时下面全部变成空操作，不会有代码体积开销。
 */

#if DEBUG_UART_ENABLE

void debug_init(void);
void debug_text(const char *text);
void debug_char(char character);
void debug_u32(uint32_t value);
void debug_i32(int32_t value);
void debug_hex(uint32_t value, uint8_t digits);
/* 把放大 10^decimals 的整数按定点输出，例如 debug_fixed(-5, 1) -> "-0.5"。 */
void debug_fixed(int32_t scaled_value, uint8_t decimals);
void debug_end_line(void);

#else

#define debug_init() ((void)0)
#define debug_text(text) ((void)0)
#define debug_char(character) ((void)0)
#define debug_u32(value) ((void)0)
#define debug_i32(value) ((void)0)
#define debug_hex(value, digits) ((void)0)
#define debug_fixed(scaled_value, decimals) ((void)0)
#define debug_end_line() ((void)0)

#endif

#endif
