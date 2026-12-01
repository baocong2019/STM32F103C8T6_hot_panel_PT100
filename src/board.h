#ifndef BOARD_H
#define BOARD_H

/*
 * board.h —— 板级驱动对外接口
 *
 * 上层模块只通过这里访问硬件，具体寄存器操作都在 board.c 里。
 * 引脚对应关系见 board.c 文件开头。
 */

#include <stdbool.h>
#include <stdint.h>

/* 初始化 GPIO/SPI1 并设置各引脚默认电平；在 main() 最前面调用。 */
void board_init(void);

/* 启动 1 ms SysTick 中断。 */
void board_start_tick(void);

/* 在 SysTick 中断里调用，毫秒计数 +1。 */
void board_systick_1ms(void);

/* 开机以来的毫秒数（32 位会回绕，比较时用有符号差值）。 */
uint32_t board_millis(void);

/* 读 EC11 的 A/B 相：bit0 = A，bit1 = B。 */
uint8_t board_encoder_phase(void);

/* 按键是否按下（低电平有效）。 */
bool board_key_down(void);

/* 呼吸灯（PB12，低电平点亮）。 */
void board_bre_led(bool on);

/* 蜂鸣器（PB8，高电平响）。 */
void board_buzzer(bool on);

/* 加热片 MOS（PB1/PT_IO，高电平导通）。 */
void board_heater(bool on);

/* 软件 I²C 的位操作：SCL/SDA 电平与 SDA 回读。 */
void board_i2c_scl(bool high);
void board_i2c_sda(bool high);
bool board_i2c_sda_read(void);
void board_i2c_half_delay(void);

/* SPI1 片选与单字节全双工收发（MAX31865 用）。 */
void board_spi1_select(bool active);
uint8_t board_spi1_transfer(uint8_t value);

/* 微秒级忙等（按主频缩放），用于片选建立/保持时间。 */
void board_delay_us(uint32_t microseconds);

/* USART1 调试串口：初始化与阻塞发送。 */
void board_usart1_init(uint32_t baud_rate);
void board_usart1_write(const char *data, uint16_t length);

#endif
