#ifndef __OLED_H
#define __OLED_H

#include "main.h"

#define OLED_ADDR   0x78      /* 0x3C << 1 */
#define OLED_WIDTH  128
#define OLED_HEIGHT 64

void OLED_Init(void);
void OLED_Clear(void);
void OLED_Flush(void);
void OLED_DrawString(uint8_t x, uint8_t page, const char *s);
void OLED_DrawNum(uint8_t x, uint8_t page, int32_t v);
void OLED_DrawHex2(uint8_t x, uint8_t page, uint8_t v);

#endif
