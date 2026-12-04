#include "led.h"
#include "main.h"      /* HAL 함수, GROW_LEDs_Pin / GROW_LEDs_GPIO_Port 정의 */
#include "config.h"    /* GROW_LED_ACTIVE_LOW */

/*
 * 보광 LED 드라이버 (FR-06, SR-01)
 * 하드웨어: PA9(GROW_LEDs) 푸시풀 출력. CubeMX 초기 레벨은 RESET(Low)
 *
 * 핀 라벨은 .ioc 기준(GROW_LEDs)을 그대로 쓴다. 라벨이 바뀌면 아래 두 줄만 고친다.
 */
#define GROW_LED_PORT   GROW_LEDs_GPIO_Port
#define GROW_LED_PIN    GROW_LEDs_Pin

#if GROW_LED_ACTIVE_LOW
#define GROW_LED_LEVEL_ON   GPIO_PIN_RESET
#define GROW_LED_LEVEL_OFF  GPIO_PIN_SET
#else
#define GROW_LED_LEVEL_ON   GPIO_PIN_SET
#define GROW_LED_LEVEL_OFF  GPIO_PIN_RESET
#endif

/* static 전역: 마지막으로 출력한 LED 상태 */
static bool is_on = false;

/*
 * SR-01: 리셋 직후 LED OFF 보장
 * MX_GPIO_Init()에서 이미 Low로 시작하지만, 극성이나 .ioc가 바뀌어도 안전하도록 명시적으로 끈다
 */
app_status_t led_init(void)
{
    led_set(false);
    return APP_OK;
}

/* 핀 출력은 이 함수에서만 → 극성 처리가 한 곳에만 있게 함 */
void led_set(bool on)
{
    HAL_GPIO_WritePin(GROW_LED_PORT, GROW_LED_PIN, on ? GROW_LED_LEVEL_ON : GROW_LED_LEVEL_OFF);
    is_on = on;
}

bool led_is_on(void)
{
    return is_on;
}
