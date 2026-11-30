#include "lighting.h"
#include <stdbool.h>
#include "led.h"
#include "config.h"

/*
 * 보광 판단 로직 (FR-06, FR-10)
 * HAL을 직접 부르지 않고 led 드라이버 함수만 사용한다.
 *
 * 히스테리시스: 두 임계값 사이(LIGHT_ON_LUX ~ LIGHT_OFF_LUX)에서는 상태를 유지해
 * 경계값 근처에서 LED가 깜빡이는 것을 막는다.
 *
 *   lux < LIGHT_ON_LUX   → ON
 *   lux > LIGHT_OFF_LUX  → OFF
 *   그 사이 / 센서 에러   → 이전 상태 유지
 */

#if LIGHT_ON_LUX >= LIGHT_OFF_LUX
#error "LIGHT_ON_LUX는 LIGHT_OFF_LUX보다 작아야 함 (히스테리시스 구간 필요)"
#endif

/* static 전역: 이 파일 안에서만 보이는 현재 보광 판단 결과 */
static bool led_on = false;

void lighting_init(void)
{
    /* 시작은 OFF (SR-01). 실제 출력 OFF는 led_init()이 보장하고, 여기서는 판단 상태만 맞춘다 */
    led_on = false;
}

void lighting_update(app_status_t light_status, uint16_t lux)
{
    /* FR-10: 센서 에러면 판단하지 않고 LED 상태 유지 */
    if (light_status != APP_OK)
    {
        return;
    }

    /* FR-06: 임계값 비교. 사이 구간이면 아무것도 바꾸지 않음 */
    if (!led_on && (lux < LIGHT_ON_LUX))
    {
        led_on = true;
        led_set(true);
    }
    else if (led_on && (lux > LIGHT_OFF_LUX))
    {
        led_on = false;
        led_set(false);
    }
}
