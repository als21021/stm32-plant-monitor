/*
 * light_sensor.c
 *
 * BH1750 조도 센서 (I2C) 드라이버
 * 핀 번호는 코드에 없고, CubeMX가 생성한 hi2c1 설정을 그대로 사용함
 */

#include "light_sensor.h"
#include "i2c.h"    // hi2c1 핸들 선언 (HAL 타입, 핀 정의 포함)

/* I2C 버스 복구용 값 (I2C 규격으로 정해진 값이라 튜닝 대상 아님) */
#define I2C_BUS_CLEAR_CLOCKS    9U      // 센서가 보내던 1바이트 + ACK를 끝내는 클록 수
#define I2C_HALF_CLOCK_LOOPS    200U    // SCL 반 주기 대기 루프 (100MHz에서 5us 이상, 100kHz 이하)

/* 타이밍 관리용 변수 (이 파일 안에서만 사용) */
static uint32_t light_start_tick = 0;   // 기준 시각 (ms)
static uint32_t light_wait_ms    = 0;   // 기준 시각으로부터 기다릴 시간 (ms)

/* 통신 실패 후 true: 다음 읽기 차례에 측정값 대신 복구부터 시도 (FR-10) */
static bool light_needs_recovery = false;

/* HAL 반환값을 공통 반환값으로 변환 (HAL 타입은 이 파일 밖으로 내보내지 않음) */
static app_status_t to_app_status(HAL_StatusTypeDef ret)
{
    if (ret == HAL_OK)
    {
        return APP_OK;
    }
    if (ret == HAL_TIMEOUT)
    {
        return APP_ERR_TIMEOUT;
    }
    return APP_ERR_COMM;    // HAL_ERROR, HAL_BUSY: 배선·주소·풀업 저항 확인
}

/* 1바이트 명령 전송 */
static app_status_t send_command(uint8_t cmd)
{
    return to_app_status(
        HAL_I2C_Master_Transmit(&hi2c1, LIGHT_I2C_ADDR, &cmd, 1, LIGHT_I2C_TIMEOUT_MS));
}

/* 전원 ON + 연속 고해상도 측정 시작. 실패하면 다음 읽기 차례에 복구하도록 표시 */
static app_status_t start_measurement(void)
{
    app_status_t status = send_command(BH1750_CMD_POWER_ON);
    if (status == APP_OK)
    {
        status = send_command(BH1750_CMD_CONT_H);
    }

    light_needs_recovery = (status != APP_OK);
    return status;
}

/* SCL 반 주기 대기. 수 us라 HAL_Delay(최소 1ms)를 쓰지 않음 (NFR-04) */
static void half_clock_delay(void)
{
    for (volatile uint32_t i = 0; i < I2C_HALF_CLOCK_LOOPS; i++)
    {
    }
}

/*
 * I2C 버스 복구
 * 통신 도중 선이 끊기면 센서가 SDA를 Low로 잡고 있거나 I2C 주변장치가 BUSY에 멈출 수 있음.
 * SCL을 직접 흔들어 센서가 SDA를 놓게 한 뒤 I2C1을 다시 초기화함 (전체 1ms 미만)
 */
static void recover_bus(void)
{
    GPIO_InitTypeDef gpio = {0};

    (void)HAL_I2C_DeInit(&hi2c1);

    /* SCL, SDA를 오픈 드레인 출력으로 바꾸고 둘 다 놓음(High) */
    HAL_GPIO_WritePin(BH1750_SCL_GPIO_Port, BH1750_SCL_Pin, GPIO_PIN_SET);
    HAL_GPIO_WritePin(BH1750_SDA_GPIO_Port, BH1750_SDA_Pin, GPIO_PIN_SET);
    gpio.Mode  = GPIO_MODE_OUTPUT_OD;
    gpio.Pull  = GPIO_NOPULL;
    gpio.Speed = GPIO_SPEED_FREQ_LOW;
    gpio.Pin   = BH1750_SCL_Pin;
    HAL_GPIO_Init(BH1750_SCL_GPIO_Port, &gpio);
    gpio.Pin   = BH1750_SDA_Pin;
    HAL_GPIO_Init(BH1750_SDA_GPIO_Port, &gpio);
    half_clock_delay();

    /* 센서가 SDA를 놓을 때까지 클록 공급 */
    for (uint32_t i = 0; (i < I2C_BUS_CLEAR_CLOCKS) &&
         (HAL_GPIO_ReadPin(BH1750_SDA_GPIO_Port, BH1750_SDA_Pin) == GPIO_PIN_RESET); i++)
    {
        HAL_GPIO_WritePin(BH1750_SCL_GPIO_Port, BH1750_SCL_Pin, GPIO_PIN_RESET);
        half_clock_delay();
        HAL_GPIO_WritePin(BH1750_SCL_GPIO_Port, BH1750_SCL_Pin, GPIO_PIN_SET);
        half_clock_delay();
    }

    /* STOP 조건: SCL이 High인 동안 SDA를 Low → High */
    HAL_GPIO_WritePin(BH1750_SDA_GPIO_Port, BH1750_SDA_Pin, GPIO_PIN_RESET);
    half_clock_delay();
    HAL_GPIO_WritePin(BH1750_SDA_GPIO_Port, BH1750_SDA_Pin, GPIO_PIN_SET);
    half_clock_delay();

    /* CubeMX가 채워 둔 hi2c1.Init 설정으로 재초기화 (핀 설정은 MspInit이 되돌림).
     * MX_I2C1_Init()은 실패 시 Error_Handler()로 멈추므로 쓰지 않음.
     * 실패해도 이어지는 명령 전송이 에러가 되어 다음 주기에 다시 시도함 */
    (void)HAL_I2C_Init(&hi2c1);
}

app_status_t light_sensor_init(uint32_t now_ms)
{
    /* 기준 시각 기록: 첫 측정이 끝날 때까지 LIGHT_MEASURE_WAIT_MS 기다림
     * (init이 실패해도 타이밍은 동작하도록 통신 전에 먼저 기록) */
    light_start_tick = now_ms;
    light_wait_ms    = LIGHT_MEASURE_WAIT_MS;

    return start_measurement();   // 여기서 기다리지 않음 (대기는 period_elapsed에서 처리)
}

bool light_sensor_period_elapsed(uint32_t now_ms)
{
    /* 현재 시각 - 기준 시각 >= 기다릴 시간 이면 읽을 차례 (NFR-04)
     * 부호 없는 뺄셈이라 약 49.7일 뒤 tick이 한 바퀴 돌아도 정상 동작함 */
    if ((now_ms - light_start_tick) >= light_wait_ms)
    {
        light_start_tick = now_ms;               // 다음 주기의 기준 시각 갱신
        light_wait_ms    = LIGHT_READ_PERIOD_MS; // 이후부터는 읽기 주기 간격 (FR-03)
        return true;
    }

    return false;
}

app_status_t light_sensor_read(uint16_t *lux)
{
    uint8_t buf[2];
    app_status_t status;

    /* 직전에 통신이 실패했으면 버스 복구 + 센서 재설정.
     * 다시 꽂힌 센서는 측정이 꺼진 상태라, 바로 읽으면 0이 정상값처럼 나옴 */
    if (light_needs_recovery)
    {
        recover_bus();
        status = start_measurement();
        if (status != APP_OK)
        {
            return status;  // 아직 응답 없음. 다음 주기에 다시 시도
        }
        light_wait_ms = LIGHT_MEASURE_WAIT_MS;  // 첫 측정이 끝나면 바로 읽도록 대기 시간 단축
        return APP_ERR_NOT_READY;
    }

    /* 센서에서 2바이트 수신 (상위 바이트, 하위 바이트 순서) */
    status = to_app_status(
        HAL_I2C_Master_Receive(&hi2c1, LIGHT_I2C_ADDR, buf, 2, LIGHT_I2C_TIMEOUT_MS));
    if (status != APP_OK)
    {
        light_needs_recovery = true;
        return status;  // 실패 시 lux 값은 건드리지 않음
    }

    /* 2바이트를 16비트 값으로 합치기 */
    uint16_t raw = (uint16_t)((buf[0] << 8) | buf[1]);

    /* 0은 실제 어둠일 수도, 읽기 사이에 센서 전원이 끊겨 측정이 꺼진 것일 수도 있음.
     * 어두울 때 다시 보내도 문제없으므로 측정 시작 명령을 다시 보냄 (실패하면 다음 주기에 복구) */
    if (raw == 0U)
    {
        (void)start_measurement();
    }

    /* 원시값을 lux로 변환 (raw / 1.2). 곱셈이 16비트를 넘으므로 32비트로 계산 */
    *lux = (uint16_t)(((uint32_t)raw * BH1750_LUX_NUMERATOR) / BH1750_LUX_DENOMINATOR);

    return APP_OK;
}
