#include "oled.h"

#include <stdint.h>

#include "app_config.h"
#include "board.h"

#define OLED_WIDTH 128U
#define OLED_HEIGHT 64U
#define OLED_PAGES (OLED_HEIGHT / 8U)

static uint8_t framebuffer[OLED_WIDTH * OLED_PAGES];
static uint8_t displayed[OLED_WIDTH * OLED_PAGES];
static bool display_synced;

static void i2c_start(void)
{
    board_i2c_sda(true);
    board_i2c_scl(true);
    board_i2c_half_delay();
    board_i2c_sda(false);
    board_i2c_half_delay();
    board_i2c_scl(false);
}

static void i2c_stop(void)
{
    board_i2c_sda(false);
    board_i2c_scl(true);
    board_i2c_half_delay();
    board_i2c_sda(true);
    board_i2c_half_delay();
}

static bool i2c_write(uint8_t value)
{
    for (uint8_t bit_index = 0; bit_index < 8U; ++bit_index) {
        board_i2c_sda((value & 0x80U) != 0U);
        board_i2c_half_delay();
        board_i2c_scl(true);
        board_i2c_half_delay();
        board_i2c_scl(false);
        value <<= 1U;
    }
    board_i2c_sda(true);
    board_i2c_half_delay();
    board_i2c_scl(true);
    board_i2c_half_delay();
    bool acknowledged = !board_i2c_sda_read();
    board_i2c_scl(false);
    return acknowledged;
}

static bool oled_packet(uint8_t control, const uint8_t *bytes, uint16_t length)
{
    bool succeeded;

    i2c_start();
    succeeded = i2c_write((uint8_t)(OLED_I2C_ADDRESS << 1U));
    if (succeeded) {
        succeeded = i2c_write(control);
    }
    for (uint16_t byte_index = 0; byte_index < length && succeeded; ++byte_index) {
        succeeded = i2c_write(bytes[byte_index]);
    }
    i2c_stop();
    return succeeded;
}

bool oled_init(void)
{
    static const uint8_t setup[] = {
        0xAE, 0xD5, 0x80, 0xA8, 0x3F, 0xD3, 0x00, 0x40,
        0x8D, 0x14, 0x20, 0x02, 0xA1, 0xC8, 0xDA, 0x12,
        0x81, 0x7F, 0xD9, 0xF1, 0xDB, 0x40, 0xA4, 0xA6, 0xAF
    };

    /* 控制器重新上电后显存内容未知，下一帧必须整屏重发。 */
    display_synced = false;
    return oled_packet(0x00U, setup, sizeof(setup));
}

static void draw_pixel(uint8_t x_position, uint8_t y_position, bool on)
{
    uint16_t pixel_index;
    uint8_t pixel_mask;

    if (x_position >= OLED_WIDTH || y_position >= OLED_HEIGHT) {
        return;
    }
    pixel_index = (uint16_t)((y_position / 8U) * OLED_WIDTH + x_position);
    pixel_mask = (uint8_t)(1U << (y_position & 7U));
    if (on) {
        framebuffer[pixel_index] |= pixel_mask;
    } else {
        framebuffer[pixel_index] &= (uint8_t)~pixel_mask;
    }
}

static void fill_rectangle(uint8_t x_position, uint8_t y_position,
                           uint8_t width, uint8_t height, bool on)
{
    for (uint8_t row = 0; row < height; ++row) {
        for (uint8_t column = 0; column < width; ++column) {
            draw_pixel((uint8_t)(x_position + column), (uint8_t)(y_position + row), on);
        }
    }
}

static const uint8_t *glyph_for(char character)
{
    static const uint8_t glyphs[][5] = {
        {0x3E, 0x51, 0x49, 0x45, 0x3E},
        {0x00, 0x42, 0x7F, 0x40, 0x00},
        {0x42, 0x61, 0x51, 0x49, 0x46},
        {0x21, 0x41, 0x45, 0x4B, 0x31},
        {0x18, 0x14, 0x12, 0x7F, 0x10},
        {0x27, 0x45, 0x45, 0x45, 0x39},
        {0x3C, 0x4A, 0x49, 0x49, 0x30},
        {0x01, 0x71, 0x09, 0x05, 0x03},
        {0x36, 0x49, 0x49, 0x49, 0x36},
        {0x06, 0x49, 0x49, 0x29, 0x1E},
        {0x3E, 0x41, 0x41, 0x41, 0x22},
        {0x7F, 0x49, 0x49, 0x49, 0x41},
        {0x7F, 0x09, 0x09, 0x09, 0x01},
        {0x00, 0x41, 0x7F, 0x41, 0x00},
        {0x46, 0x49, 0x49, 0x49, 0x31},
        {0x01, 0x01, 0x7F, 0x01, 0x01},
        {0x1F, 0x20, 0x40, 0x20, 0x1F},
        {0x3F, 0x40, 0x38, 0x40, 0x3F},
        {0x00, 0x60, 0x60, 0x00, 0x00},
        {0x08, 0x08, 0x08, 0x08, 0x08},
        {0x06, 0x09, 0x09, 0x06, 0x00},
        {0x7F, 0x02, 0x0C, 0x02, 0x7F},
        {0x7F, 0x41, 0x41, 0x22, 0x1C},
        {0x3E, 0x41, 0x41, 0x41, 0x3E},
        {0x7F, 0x04, 0x08, 0x10, 0x7F}
    };
    static const char symbols[] = "0123456789CEFISTVW.-oMDON";

    for (uint8_t glyph_index = 0; glyph_index < sizeof(symbols) - 1U; ++glyph_index) {
        if (symbols[glyph_index] == character) {
            return glyphs[glyph_index];
        }
    }
    return 0;
}

static void draw_character(uint8_t x_position, uint8_t y_position,
                           char character, uint8_t scale, bool on)
{
    const uint8_t *glyph = glyph_for(character);

    if (glyph == 0) {
        return;
    }
    for (uint8_t column = 0; column < 5U; ++column) {
        for (uint8_t row = 0; row < 7U; ++row) {
            if ((glyph[column] & (1U << row)) != 0U) {
                fill_rectangle((uint8_t)(x_position + column * scale),
                               (uint8_t)(y_position + row * scale), scale, scale, on);
            }
        }
    }
}

static void draw_text(uint8_t x_position, uint8_t y_position,
                      const char *text, uint8_t scale, bool on)
{
    while (*text != '\0') {
        draw_character(x_position, y_position, *text, scale, on);
        x_position = (uint8_t)(x_position + 6U * scale);
        ++text;
    }
}

static uint8_t append_unsigned(char *output, uint16_t value)
{
    char reversed[5];
    uint8_t digits = 0;

    do {
        reversed[digits++] = (char)('0' + value % 10U);
        value /= 10U;
    } while (value != 0U);
    for (uint8_t digit_index = 0; digit_index < digits; ++digit_index) {
        output[digit_index] = reversed[digits - digit_index - 1U];
    }
    output[digits] = '\0';
    return digits;
}

static uint8_t format_current(char *output, int16_t temperature_tenths_c)
{
    int32_t bounded = temperature_tenths_c;
    uint8_t length = 0;

    if (bounded < -999) {
        bounded = -999;
    } else if (bounded > 9999) {
        bounded = 9999;
    }
    if (bounded < 0) {
        output[length++] = '-';
        bounded = -bounded;
    }
    length += append_unsigned(output + length, (uint16_t)(bounded / 10));
    output[length++] = '.';
    output[length++] = (char)('0' + bounded % 10);
    output[length] = '\0';
    return length;
}

static void draw_screen(const UiState *state)
{
    char current_text[8];
    char target_text[5];
    uint8_t current_length;
    uint8_t target_length;
    uint8_t target_x;
    uint8_t current_x;
    uint8_t unit_x;

    for (uint16_t byte_index = 0; byte_index < sizeof(framebuffer); ++byte_index) {
        framebuffer[byte_index] = 0;
    }

    /* 左上角显示当前模式，右上角显示目标温度；编辑时目标反白。 */
    draw_text(2U, 2U, state->editing ? "EDIT" : "VIEW", 1U, true);
    target_length = append_unsigned(target_text, (uint16_t)state->target_c);
    target_x = (uint8_t)(OLED_WIDTH - (4U + target_length) * 6U - 2U);
    if (state->editing) {
        fill_rectangle((uint8_t)(target_x - 2U), 0U,
                       (uint8_t)(OLED_WIDTH - target_x + 2U), 11U, true);
    }
    draw_text(target_x, 2U, "SET ", 1U, !state->editing);
    draw_text((uint8_t)(target_x + 24U), 2U, target_text, 1U, !state->editing);

    /* 当前温度用 3 倍字号居中，单位 °C 排在右侧，o 作度数符号。
       传感器未接或读数无效时显示 "--.-"，避免把旧值或假值当真温度。 */
    if (state->sensor_ok) {
        current_length = format_current(current_text, state->current_tenths_c);
    } else {
        current_text[0] = '-';
        current_text[1] = '-';
        current_text[2] = '.';
        current_text[3] = '-';
        current_text[4] = '\0';
        current_length = 4U;
    }
    current_x = (uint8_t)((OLED_WIDTH - current_length * 18U) / 2U);
    draw_text(current_x, 24U, current_text, 3U, true);
    unit_x = (uint8_t)(current_x + current_length * 18U + 2U);
    draw_character(unit_x, 22U, 'o', 1U, true);
    draw_character((uint8_t)(unit_x - 1U), 30U, 'C', 2U, true);

    /* 底部运行计时：TIME mm:ss；到达目标后标签变 DONE，时间冻结。 */
    {
        char time_text[6];
        uint16_t seconds = state->elapsed_s;

        time_text[0] = (char)('0' + (seconds / 60U) / 10U);
        time_text[1] = (char)('0' + (seconds / 60U) % 10U);
        time_text[2] = ':';
        time_text[3] = (char)('0' + (seconds % 60U) / 10U);
        time_text[4] = (char)('0' + (seconds % 60U) % 10U);
        time_text[5] = '\0';
        draw_text(2U, 54U, state->target_reached ? "DONE" : "TIME", 1U, true);
        draw_text(28U, 54U, time_text, 1U, true);
    }
}

bool oled_render(const UiState *state)
{
    uint8_t page_setup[3];

    draw_screen(state);

    /* 只发送内容有变化的页，旋钮调温时通常只需刷新第一页。 */
    for (uint8_t page = 0; page < OLED_PAGES; ++page) {
        uint16_t offset = (uint16_t)page * OLED_WIDTH;
        bool changed = !display_synced;

        for (uint16_t byte_index = 0; byte_index < OLED_WIDTH && !changed; ++byte_index) {
            if (framebuffer[offset + byte_index] != displayed[offset + byte_index]) {
                changed = true;
            }
        }
        if (!changed) {
            continue;
        }

        page_setup[0] = (uint8_t)(0xB0U + page);
        page_setup[1] = 0x00U;
        page_setup[2] = 0x10U;
        if (!oled_packet(0x00U, page_setup, sizeof(page_setup)) ||
            !oled_packet(0x40U, &framebuffer[offset], OLED_WIDTH)) {
            display_synced = false;
            return false;
        }
        for (uint16_t byte_index = 0; byte_index < OLED_WIDTH; ++byte_index) {
            displayed[offset + byte_index] = framebuffer[offset + byte_index];
        }
    }
    display_synced = true;
    return true;
}
