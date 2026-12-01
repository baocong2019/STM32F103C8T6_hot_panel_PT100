#ifndef MAX31865_H
#define MAX31865_H

#include <stdbool.h>
#include <stdint.h>

/*
 * MAX31865 三线制 PT100 驱动。
 *
 * 一次完整的采样分三步完成，整个过程由 max31865_poll() 用毫秒时间戳推进，
 * 不阻塞主循环：打开偏置 -> 单次转换 -> 读取结果并关闭偏置。这样旋钮和屏幕
 * 刷新不会被 70 多毫秒的转换等待拖慢。
 *
 * 典型用法：
 *   if (max31865_init()) {                 // 上电初始化，失败可每秒重试
 *       max31865_poll(board_millis());     // 主循环里反复调用
 *       if (max31865_take_sample(&s)) { ... }
 *   }
 */

/* 故障寄存器（0x07）位定义，可直接与 Max31865Sample.fault 比较。 */
#define MAX31865_FAULT_RTD_HIGH 0x80U   /* RTD 阻值超过上限，多为未接传感器 */
#define MAX31865_FAULT_RTD_LOW 0x40U    /* RTD 阻值低于下限，多为短路 */
#define MAX31865_FAULT_REFIN_HIGH 0x20U /* REFIN+ 电压异常 */
#define MAX31865_FAULT_REFIN_LOW 0x10U  /* REFIN- 电压过低 */
#define MAX31865_FAULT_RTDIN_LOW 0x08U  /* RTDIN- 电压过低，多为 RTD 开路 */
#define MAX31865_FAULT_OVUV 0x04U       /* 供电电压越界 */

typedef struct {
    int16_t tenths_c; /* 温度，单位 0.1 °C；valid 为 false 时内容无意义 */
    uint8_t fault;    /* 故障寄存器原始值，0 表示无故障 */
    bool valid;       /* 读数是否落在配置的测量窗口内 */
} Max31865Sample;

/* 复位驱动状态、配置 3 线制与 50 Hz 滤波，并回读配置字确认芯片应答。 */
bool max31865_init(void);

/* 每轮主循环调用一次，用 board_millis() 的时间推进采样状态机。 */
void max31865_poll(uint32_t now_ms);

/* 取回一次已完成的采样；没有新结果时返回 false。 */
bool max31865_take_sample(Max31865Sample *sample);

#endif
