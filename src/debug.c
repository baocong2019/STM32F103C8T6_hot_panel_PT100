/*
 * debug.c —— 串口调试打印的实现
 *
 * 所有输出都走 board_usart1_write()，逐字节阻塞等待 TXE，
 * 因此只能在主循环里调用；打印量不要太大，否则会拖慢界面刷新。
 * 没有用 printf/sprintf，避免把 libc 的格式化代码链进来（省 Flash）。
 */

#include "debug.h"

#include "board.h"

#if DEBUG_UART_ENABLE

/* 求字符串长度后交给 USART 发送（不用 strlen，省一次库调用）。 */
static void debug_write(const char *text)
{
    uint16_t length = 0U;

    while (text[length] != '\0') {
        ++length;
    }
    board_usart1_write(text, length);
}

void debug_init(void)
{
    board_usart1_init(DEBUG_UART_BAUDRATE);
}

void debug_text(const char *text)
{
    debug_write(text);
}

void debug_char(char character)
{
    board_usart1_write(&character, 1U);
}

/* 无符号十进制：先倒序取余，再反向输出。 */
void debug_u32(uint32_t value)
{
    char digits[10];
    uint8_t count = 0U;

    do {
        digits[count] = (char)('0' + value % 10U);
        ++count;
        value /= 10U;
    } while (value != 0U);

    while (count > 0U) {
        --count;
        debug_char(digits[count]);
    }
}

/*
 * 有符号十进制：负数取绝对值时先 +1 再取反，避免 INT32_MIN 溢出。
 */
void debug_i32(int32_t value)
{
    if (value < 0) {
        debug_char('-');
        debug_u32((uint32_t)(-(value + 1)) + 1U);
    } else {
        debug_u32((uint32_t)value);
    }
}

/* 固定位数十六进制，比如 debug_hex(0x0A, 2) 输出 "0A"。 */
void debug_hex(uint32_t value, uint8_t digits)
{
    static const char hex_digits[] = "0123456789ABCDEF";

    while (digits > 0U) {
        --digits;
        debug_char(hex_digits[(value >> (digits * 4U)) & 0x0FU]);
    }
}

/*
 * 定点输出：scaled_value 是“实际值 × 10^decimals”，例如 123 表示 12.3（decimals=1）。
 * 用来打印温度、占空比这类带一位小数的量。
 */
void debug_fixed(int32_t scaled_value, uint8_t decimals)
{
    uint32_t divider = 1U;
    uint32_t magnitude;
    uint32_t fraction;

    for (uint8_t index = 0; index < decimals; ++index) {
        divider *= 10U;
    }

    if (scaled_value < 0) {
        debug_char('-');
        magnitude = (uint32_t)(-(scaled_value + 1)) + 1U;
    } else {
        magnitude = (uint32_t)scaled_value;
    }

    debug_u32(magnitude / divider);
    if (decimals > 0U) {
        fraction = magnitude % divider;
        debug_char('.');
        for (uint32_t place = divider / 10U; place > 0U; place /= 10U) {
            debug_char((char)('0' + (fraction / place) % 10U));
        }
    }
}

void debug_end_line(void)
{
    debug_write("\r\n");
}

#endif
