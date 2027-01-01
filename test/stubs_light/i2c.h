/* light_sensor.c 호스트 테스트용 가짜 HAL. 동작은 test_light_sensor.c에 있다 */
#ifndef STUB_I2C_H
#define STUB_I2C_H

#include <stdint.h>

typedef enum { HAL_OK, HAL_ERROR, HAL_BUSY, HAL_TIMEOUT } HAL_StatusTypeDef;
typedef enum { GPIO_PIN_RESET = 0, GPIO_PIN_SET } GPIO_PinState;
typedef struct { int unused; } I2C_HandleTypeDef;
typedef struct { int unused; } GPIO_TypeDef;
typedef struct { uint32_t Pin, Mode, Pull, Speed, Alternate; } GPIO_InitTypeDef;

#define GPIO_MODE_OUTPUT_OD   1U
#define GPIO_NOPULL           0U
#define GPIO_SPEED_FREQ_LOW   0U

extern I2C_HandleTypeDef hi2c1;
extern GPIO_TypeDef fake_gpiob;
#define BH1750_SCL_Pin        0x0100U
#define BH1750_SCL_GPIO_Port  (&fake_gpiob)
#define BH1750_SDA_Pin        0x0200U
#define BH1750_SDA_GPIO_Port  (&fake_gpiob)

HAL_StatusTypeDef HAL_I2C_Init(I2C_HandleTypeDef *h);
HAL_StatusTypeDef HAL_I2C_DeInit(I2C_HandleTypeDef *h);
HAL_StatusTypeDef HAL_I2C_Master_Transmit(I2C_HandleTypeDef *h, uint16_t addr, uint8_t *data, uint16_t size, uint32_t timeout);
HAL_StatusTypeDef HAL_I2C_Master_Receive(I2C_HandleTypeDef *h, uint16_t addr, uint8_t *data, uint16_t size, uint32_t timeout);
void HAL_GPIO_Init(GPIO_TypeDef *port, GPIO_InitTypeDef *init);
void HAL_GPIO_WritePin(GPIO_TypeDef *port, uint16_t pin, GPIO_PinState state);
GPIO_PinState HAL_GPIO_ReadPin(GPIO_TypeDef *port, uint16_t pin);

#endif /* STUB_I2C_H */
