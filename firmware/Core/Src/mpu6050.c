#include "mpu6050.h"

extern I2C_HandleTypeDef hi2c2;

static uint8_t wr(uint8_t reg, uint8_t val)
{
  return (HAL_I2C_Mem_Write(&hi2c2, MPU_ADDR, reg, 1, &val, 1, 10) == HAL_OK) ? 0 : 1;
}

void MPU_Init(void)
{
  HAL_Delay(50);
  wr(0x6B, 0x00);      /* 退出睡眠 */
  HAL_Delay(50);
  wr(0x19, 0x09);      /* 采样率 1k/10 = 100Hz */
  wr(0x1C, 0x00);      /* 加速度 ±2g */
  wr(0x1B, 0x00);      /* 陀螺 ±250dps */
  wr(0x37, 0x00);      /* 先关中断，用轮询 */
}

uint8_t MPU_ReadAccel(int16_t *ax, int16_t *ay, int16_t *az)
{
  uint8_t buf[6];

  if (HAL_I2C_Mem_Read(&hi2c2, MPU_ADDR, 0x3B, 1, buf, 6, 10) != HAL_OK)
    return 1;

  *ax = (int16_t)((buf[0] << 8) | buf[1]);
  *ay = (int16_t)((buf[2] << 8) | buf[3]);
  *az = (int16_t)((buf[4] << 8) | buf[5]);
  return 0;
}
