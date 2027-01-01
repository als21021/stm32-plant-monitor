/*
 * light_sensor.c 호스트(PC) 단위 테스트: 통신 실패 후 자동 복구 (FR-10)
 * HAL을 가짜 BH1750 + I2C 버스로 바꿔 끼운다.
 * 실행: make -C test
 */
#include <stdio.h>
#include <stdint.h>
#include <stdbool.h>

#include "light_sensor.h"
#include "i2c.h"
#include "config.h"

I2C_HandleTypeDef hi2c1;
GPIO_TypeDef fake_gpiob;

/* ---- 가짜 센서와 버스 ---- */
static bool     connected;      /* 선이 연결되어 있는지 */
static bool     powered_on;     /* POWER_ON 명령을 받았는지 (전원이 끊기면 false) */
static bool     measuring;      /* 연속 측정 중인지 */
static uint16_t sensor_raw;
static bool     periph_busy;    /* I2C 주변장치가 BUSY에 멈춤 → 재초기화해야 풀림 */
static bool     periph_ready;
static int      sda_low_clocks; /* 센서가 SDA를 놓을 때까지 필요한 클록 수 */
static GPIO_PinState scl;
static int      recover_calls;
static int      tx_calls;

static bool bus_ok(void) { return periph_ready && !periph_busy && (sda_low_clocks == 0); }

HAL_StatusTypeDef HAL_I2C_Init(I2C_HandleTypeDef *h)
{
    (void)h; periph_ready = true; periph_busy = false; recover_calls++;
    return HAL_OK;
}
HAL_StatusTypeDef HAL_I2C_DeInit(I2C_HandleTypeDef *h) { (void)h; periph_ready = false; return HAL_OK; }

HAL_StatusTypeDef HAL_I2C_Master_Transmit(I2C_HandleTypeDef *h, uint16_t addr, uint8_t *data, uint16_t size, uint32_t timeout)
{
    (void)h; (void)addr; (void)size; (void)timeout;
    tx_calls++;
    if (!bus_ok()) { return HAL_BUSY; }
    if (!connected) { return HAL_ERROR; }
    if (data[0] == BH1750_CMD_POWER_ON) { powered_on = true; }
    if ((data[0] == BH1750_CMD_CONT_H) && powered_on) { measuring = true; }
    return HAL_OK;
}

HAL_StatusTypeDef HAL_I2C_Master_Receive(I2C_HandleTypeDef *h, uint16_t addr, uint8_t *data, uint16_t size, uint32_t timeout)
{
    (void)h; (void)addr; (void)size; (void)timeout;
    if (!bus_ok()) { return HAL_BUSY; }
    if (!connected) { return HAL_ERROR; }
    uint16_t raw = measuring ? sensor_raw : 0U;   /* 측정이 꺼져 있으면 0 */
    data[0] = (uint8_t)(raw >> 8);
    data[1] = (uint8_t)raw;
    return HAL_OK;
}

void HAL_GPIO_Init(GPIO_TypeDef *port, GPIO_InitTypeDef *init) { (void)port; (void)init; }
void HAL_GPIO_WritePin(GPIO_TypeDef *port, uint16_t pin, GPIO_PinState state)
{
    (void)port;
    if (pin != BH1750_SCL_Pin) { return; }
    if ((scl == GPIO_PIN_RESET) && (state == GPIO_PIN_SET) && (sda_low_clocks > 0)) { sda_low_clocks--; }
    scl = state;
}
GPIO_PinState HAL_GPIO_ReadPin(GPIO_TypeDef *port, uint16_t pin)
{
    (void)port; (void)pin;
    return (sda_low_clocks > 0) ? GPIO_PIN_RESET : GPIO_PIN_SET;
}

/* ---- 간단한 assert ---- */
static int failures = 0;
static int checks = 0;

#define CHECK(cond) do { \
    checks++; \
    if (!(cond)) { failures++; printf("  FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); } \
} while (0)

static uint32_t now;
static uint16_t lux;

static void unplug(void) { connected = false; powered_on = false; measuring = false; }

static void reset_all(void)
{
    unplug();
    connected = true;
    sensor_raw = 120U;   /* 100 lx */
    periph_busy = false;
    periph_ready = true;
    sda_low_clocks = 0;
    scl = GPIO_PIN_SET;
    now = 0;
    lux = 0;
}

/* wait_ms 뒤가 정확히 다음 읽기 차례인지 확인하고 읽기 */
static app_status_t read_after(uint32_t wait_ms)
{
    CHECK(!light_sensor_period_elapsed(now + wait_ms - 1U));
    now += wait_ms;
    CHECK(light_sensor_period_elapsed(now));
    return light_sensor_read(&lux);
}

static void start_normal(void)
{
    reset_all();
    CHECK(light_sensor_init(now) == APP_OK);
    CHECK(read_after(LIGHT_MEASURE_WAIT_MS) == APP_OK);
    CHECK(lux == 100U);
    recover_calls = 0;
    tx_calls = 0;
}

/* 복구 → 180ms 뒤 정상 값 → 이후 원래 주기 */
static void check_recovers(uint16_t expected_lux)
{
    CHECK(read_after(LIGHT_READ_PERIOD_MS) == APP_ERR_NOT_READY);
    CHECK(read_after(LIGHT_MEASURE_WAIT_MS) == APP_OK);
    CHECK(lux == expected_lux);
    CHECK(read_after(LIGHT_READ_PERIOD_MS) == APP_OK);
}

/* 정상일 때는 재초기화하지 않음 */
static void test_normal(void)
{
    start_normal();
    for (int i = 0; i < 5; i++) { CHECK(read_after(LIGHT_READ_PERIOD_MS) == APP_OK); }
    CHECK(recover_calls == 0);
    CHECK(tx_calls == 0);
}

/* 분리 → 에러 동안 lux 유지 → 재연결하면 리셋 없이 복구 (0을 정상값으로 내보내지 않음) */
static void test_unplug_and_replug(void)
{
    start_normal();
    unplug();
    for (int i = 0; i < 20; i++)
    {
        CHECK(read_after(LIGHT_READ_PERIOD_MS) == APP_ERR_COMM);
        CHECK(lux == 100U);
    }
    connected = true;
    sensor_raw = 600U;
    check_recovers(500U);
}

/* 한 번만 실패하고 바로 다시 꽂혀도 측정 모드를 다시 켬 */
static void test_single_failure(void)
{
    start_normal();
    unplug();
    CHECK(read_after(LIGHT_READ_PERIOD_MS) == APP_ERR_COMM);
    connected = true;
    check_recovers(100U);
}

/* 센서는 정상인데 I2C 주변장치가 BUSY에 멈춤 */
static void test_periph_busy(void)
{
    start_normal();
    periph_busy = true;
    CHECK(read_after(LIGHT_READ_PERIOD_MS) == APP_ERR_COMM);
    check_recovers(100U);
}

/* 센서가 SDA를 Low로 잡고 있음 (최악 9클록) */
static void test_sda_stuck(void)
{
    for (int clocks = 1; clocks <= 9; clocks++)
    {
        start_normal();
        sda_low_clocks = clocks;
        CHECK(read_after(LIGHT_READ_PERIOD_MS) == APP_ERR_COMM);
        check_recovers(100U);
    }
}

/* SDA가 계속 Low(합선 등)여도 멈추지 않고 에러만 반환 */
static void test_sda_shorted(void)
{
    start_normal();
    sda_low_clocks = 1000000;
    for (int i = 0; i < 5; i++) { CHECK(read_after(LIGHT_READ_PERIOD_MS) == APP_ERR_COMM); }
}

/* 읽기 사이에 전원만 잠깐 끊김 → 통신 에러 없이 0이 읽힘 → 다음 주기에 정상 값 */
static void test_power_blip_between_reads(void)
{
    start_normal();
    unplug();
    connected = true;
    CHECK(read_after(LIGHT_READ_PERIOD_MS) == APP_OK);
    CHECK(lux == 0U);
    CHECK(read_after(LIGHT_READ_PERIOD_MS) == APP_OK);
    CHECK(lux == 100U);
}

/* 실제로 어두우면 0을 정상값으로 계속 반환 */
static void test_dark(void)
{
    start_normal();
    sensor_raw = 0U;
    for (int i = 0; i < 5; i++) { CHECK(read_after(LIGHT_READ_PERIOD_MS) == APP_OK); CHECK(lux == 0U); }
    CHECK(recover_calls == 0);
}

/* 센서 없이 부팅 → 나중에 꽂아도 동작 */
static void test_boot_without_sensor(void)
{
    reset_all();
    connected = false;
    CHECK(light_sensor_init(now) == APP_ERR_COMM);
    CHECK(read_after(LIGHT_MEASURE_WAIT_MS) == APP_ERR_COMM);
    connected = true;
    check_recovers(100U);
}

int main(void)
{
    test_normal();
    test_unplug_and_replug();
    test_single_failure();
    test_periph_busy();
    test_sda_stuck();
    test_sda_shorted();
    test_power_blip_between_reads();
    test_dark();
    test_boot_without_sensor();

    printf("test_light_sensor: %d checks, %d failures\n", checks, failures);
    return (failures == 0) ? 0 : 1;
}
