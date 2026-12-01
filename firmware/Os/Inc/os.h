#ifndef OS_H
#define OS_H

#include "app.h"

void os_start(const app_hw_t *hw);
void os_tick(void);
void os_button_isr(void);
void os_uart_isr(void);

#endif
