#ifndef __MPU6050_H
#define __MPU6050_H

#include "main.h"

#define MPU_ADDR   (0x68 << 1)

void    MPU_Init(void);
uint8_t MPU_ReadAccel(int16_t *ax, int16_t *ay, int16_t *az);   /* 返回 0 成功 */

#endif
