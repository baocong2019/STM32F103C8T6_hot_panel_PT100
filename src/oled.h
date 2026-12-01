#ifndef OLED_H
#define OLED_H

#include <stdbool.h>

#include "ui_logic.h"

bool oled_init(void);
bool oled_render(const UiState *state);

#endif
