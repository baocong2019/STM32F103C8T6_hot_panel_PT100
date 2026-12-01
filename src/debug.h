#ifndef DEBUG_H
#define DEBUG_H

#include <stdint.h>

#include "app_config.h"

/*
 * debug.h —— 串口调试打印（USART1，PA9 = TX，115200 8N1）
 *
 * 全部是阻塞发送，只允许在主循环里调用，不要放进中断。
 * DEBUG_UART_ENABLE 置 0 时，下面所有接口都变成空宏：
 *   既不占 Flash，也不会因为少用参数而报警告。
 */

#if DEBUG_UART_ENABLE

void debug_init(void);                 /* 初始化 USART1 */
void debug_text(const char *text);     /* 输出字符串 */
void debug_char(char character);       /* 输出单个字符 */
void debug_u32(uint32_t value);        /* 输出无符号十进制 */
void debug_i32(int32_t value);         /* 输出有符号十进制 */
void debug_hex(uint32_t value, uint8_t digits); /* 输出固定位数的十六进制（大写） */

/* 把放大 10^decimals 的整数按定点输出，例如 debug_fixed(-5, 1) -> "-0.5"。 */
void debug_fixed(int32_t scaled_value, uint8_t decimals);

void debug_end_line(void);             /* 输出 CRLF */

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
