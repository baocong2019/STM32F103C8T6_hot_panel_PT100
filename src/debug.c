#include "debug.h"

#include "board.h"

#if DEBUG_UART_ENABLE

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

void debug_i32(int32_t value)
{
    if (value < 0) {
        debug_char('-');
        debug_u32((uint32_t)(-(value + 1)) + 1U);
    } else {
        debug_u32((uint32_t)value);
    }
}

void debug_hex(uint32_t value, uint8_t digits)
{
    static const char hex_digits[] = "0123456789ABCDEF";

    while (digits > 0U) {
        --digits;
        debug_char(hex_digits[(value >> (digits * 4U)) & 0x0FU]);
    }
}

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
