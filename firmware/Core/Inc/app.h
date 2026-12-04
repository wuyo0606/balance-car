#ifndef __APP_H
#define __APP_H

#include "main.h"

void App_Init(void);
void App_Loop(void);
void App_OnFrame(uint8_t cmd, const uint8_t *data, uint8_t len);

#endif
