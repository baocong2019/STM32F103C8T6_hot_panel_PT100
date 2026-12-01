#ifndef BOARD_H
#define BOARD_H

#include <stdbool.h>
#include <stdint.h>

void board_init(void);
void board_start_tick(void);
void board_systick_1ms(void);
uint32_t board_millis(void);
uint8_t board_encoder_phase(void);
bool board_key_down(void);
void board_bre_led(bool on);
void board_buzzer(bool on);
void board_i2c_scl(bool high);
void board_i2c_sda(bool high);
bool board_i2c_sda_read(void);
void board_i2c_half_delay(void);
void board_spi1_select(bool active);
uint8_t board_spi1_transfer(uint8_t value);
void board_delay_us(uint32_t microseconds);
void board_usart1_init(uint32_t baud_rate);
void board_usart1_write(const char *data, uint16_t length);

#endif
