/*
 * lighting.c 호스트(PC) 단위 테스트
 * led 드라이버는 아래 가짜 구현으로 바꿔 끼운다.
 * 실행: make -C test
 */
#include <stdio.h>
#include <stdint.h>
#include <stdbool.h>

#include "lighting.h"
#include "led.h"
#include "config.h"

/* ---- 가짜 led 드라이버 ---- */
static bool fake_on = false;
static int  fake_set_calls = 0;

app_status_t led_init(void) { fake_on = false; return APP_OK; }

void led_set(bool on)
{
    fake_set_calls++;
    fake_on = on;
}

bool led_is_on(void) { return fake_on; }

static void reset_all(void)
{
    fake_on = false;
    fake_set_calls = 0;
    lighting_init();
}

/* ---- 간단한 assert ---- */
static int failures = 0;
static int checks = 0;

#define CHECK(cond) do { \
    checks++; \
    if (!(cond)) { failures++; printf("  FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); } \
} while (0)

#define DARK    ((uint16_t)(LIGHT_ON_LUX - 1U))                    /* ON 조건 */
#define BRIGHT  ((uint16_t)(LIGHT_OFF_LUX + 1U))                   /* OFF 조건 */
#define MIDDLE  ((uint16_t)((LIGHT_ON_LUX + LIGHT_OFF_LUX) / 2U))  /* 히스테리시스 구간 */

/* 시작 직후 밝으면 OFF 유지, LED 출력 호출도 없음 */
static void test_init_off_and_bright_stays_off(void)
{
    reset_all();
    lighting_update(APP_OK, BRIGHT);
    CHECK(!fake_on);
    CHECK(fake_set_calls == 0);
}

/* FR-06: 어두우면 ON, 밝으면 OFF */
static void test_dark_on_bright_off(void)
{
    reset_all();
    lighting_update(APP_OK, DARK);
    CHECK(fake_on);
    lighting_update(APP_OK, BRIGHT);
    CHECK(!fake_on);
    CHECK(fake_set_calls == 2);
}

/* 히스테리시스 구간에서는 직전 상태 유지 (OFF → OFF, ON → ON) */
static void test_hysteresis_keeps_state(void)
{
    reset_all();
    lighting_update(APP_OK, MIDDLE);
    CHECK(!fake_on);

    lighting_update(APP_OK, DARK);
    lighting_update(APP_OK, MIDDLE);
    CHECK(fake_on);
    CHECK(fake_set_calls == 1);
}

/* 경계값: 정확히 임계값이면 바뀌지 않음 (미만일 때 ON, 초과일 때 OFF) */
static void test_exact_thresholds(void)
{
    reset_all();
    lighting_update(APP_OK, LIGHT_ON_LUX);
    CHECK(!fake_on);

    lighting_update(APP_OK, DARK);
    lighting_update(APP_OK, LIGHT_OFF_LUX);
    CHECK(fake_on);
}

/* 같은 상태가 계속되면 led_set을 반복 호출하지 않음 */
static void test_no_repeated_set(void)
{
    reset_all();
    for (int i = 0; i < 5; i++)
    {
        lighting_update(APP_OK, DARK);
    }
    CHECK(fake_on);
    CHECK(fake_set_calls == 1);
}

/* FR-10: 센서 에러면 lux 값과 관계없이 상태 유지 */
static void test_sensor_error_keeps_state(void)
{
    reset_all();
    lighting_update(APP_ERR_COMM, DARK);
    CHECK(!fake_on);
    CHECK(fake_set_calls == 0);

    lighting_update(APP_OK, DARK);
    lighting_update(APP_ERR_TIMEOUT, BRIGHT);
    CHECK(fake_on);
    CHECK(fake_set_calls == 1);

    /* 에러 복귀 후에는 정상 판단 */
    lighting_update(APP_OK, BRIGHT);
    CHECK(!fake_on);
}

/* 극단값: 0 lx, uint16_t 최대 */
static void test_extreme_values(void)
{
    reset_all();
    lighting_update(APP_OK, 0U);
    CHECK(fake_on);
    lighting_update(APP_OK, UINT16_MAX);
    CHECK(!fake_on);
}

int main(void)
{
    printf("config: LIGHT_ON_LUX=%u LIGHT_OFF_LUX=%u\n",
           (unsigned)LIGHT_ON_LUX, (unsigned)LIGHT_OFF_LUX);

    test_init_off_and_bright_stays_off();
    test_dark_on_bright_off();
    test_hysteresis_keeps_state();
    test_exact_thresholds();
    test_no_repeated_set();
    test_sensor_error_keeps_state();
    test_extreme_values();

    printf("%d checks, %d failures\n", checks, failures);
    return failures == 0 ? 0 : 1;
}
