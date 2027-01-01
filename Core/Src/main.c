/* USER CODE BEGIN Header */
/**
  ******************************************************************************
  * @file           : main.c
  * @brief          : Main program body
  ******************************************************************************
  * @attention
  *
  * Copyright (c) 2026 STMicroelectronics.
  * All rights reserved.
  *
  * This software is licensed under terms that can be found in the LICENSE file
  * in the root directory of this software component.
  * If no LICENSE file comes with this software, it is provided AS-IS.
  *
  ******************************************************************************
  */
/* USER CODE END Header */
/* Includes ------------------------------------------------------------------*/
#include "main.h"
#include "adc.h"
#include "fatfs.h"
#include "i2c.h"
#include "spi.h"
#include "usart.h"
#include "gpio.h"

/* Private includes ----------------------------------------------------------*/
/* USER CODE BEGIN Includes */
#include <stdio.h>
#include "uart_printf.h"
#include "watchdog.h"
#include "config.h"
#include "soil_sensor.h"
#include "pump.h"
#include "watering.h"
#include "light_sensor.h"
#include "lighting.h"
#include "led.h"
#include "sd_logger.h"
/* USER CODE END Includes */

/* Private typedef -----------------------------------------------------------*/
/* USER CODE BEGIN PTD */

/* USER CODE END PTD */

/* Private define ------------------------------------------------------------*/
/* USER CODE BEGIN PD */
/* CSV 열 순서는 log_csv()의 출력 형식과 맞출 것 (FR-07) */
#define LOG_CSV_HEADER    "t_ms,soil_pct,soil_raw,soil_status,water,pump,lux,light_status,led"
#define LOG_CSV_LINE_MAX  96U   /* 가장 긴 줄 약 75자 + 여유 */

/* USER CODE END PD */

/* Private macro -------------------------------------------------------------*/
/* USER CODE BEGIN PM */

/* USER CODE END PM */

/* Private variables ---------------------------------------------------------*/

/* USER CODE BEGIN PV */

/* USER CODE END PV */

/* Private function prototypes -----------------------------------------------*/
void SystemClock_Config(void);
/* USER CODE BEGIN PFP */

/* USER CODE END PFP */

/* Private user code ---------------------------------------------------------*/
/* USER CODE BEGIN 0 */
static const char *app_status_str(app_status_t s)
{
  switch (s)
  {
  case APP_OK:            return "OK";
  case APP_ERR_NOT_READY: return "NOT_READY";
  case APP_ERR_TIMEOUT:   return "TIMEOUT";
  case APP_ERR_RANGE:     return "RANGE";
  case APP_ERR_COMM:      return "COMM";
  default:                return "?";
  }
}

static const char *watering_state_str(watering_state_t s)
{
  switch (s)
  {
  case WATERING_IDLE:         return "IDLE";
  case WATERING_PUMPING:      return "PUMPING";
  case WATERING_SOAK_WAIT:    return "SOAK_WAIT";
  case WATERING_SENSOR_ERROR: return "SENSOR_ERROR";
  case WATERING_LOCKED_LIMIT: return "LOCKED_LIMIT";
  case WATERING_LOCKED_FAIL:  return "LOCKED_FAIL";
  default:                    return "?";
  }
}

/*
 * 최근 측정값 (측정 주기 로그 한 줄용, FR-07)
 * 급수·보광 흐름이 측정할 때마다 갱신하고 log_print()가 한 줄로 모아 출력한다.
 * 센서 에러 시 값은 드라이버가 건드리지 않아 마지막 정상값이 남고, 에러는 status로 표시한다.
 */
typedef struct
{
  uint8_t      moisture;      /* 토양 습도(%) */
  uint16_t     soil_raw;      /* 토양 ADC 원시값 (RANGE 에러 시 순간값, FR-11 확인용) */
  app_status_t soil_status;
  uint16_t     lux;           /* 조도(lx) */
  app_status_t light_status;
} sensor_snapshot_t;

static sensor_snapshot_t latest = {
  .soil_status  = APP_ERR_NOT_READY,   /* 첫 측정 전 */
  .light_status = APP_ERR_NOT_READY,
};

/*
 * 급수 흐름 (FR-01, FR-04, FR-05, FR-11, FR-12, SR-02, SR-03)
 * SOIL_READ_PERIOD_MS마다 토양 센서 측정 → watering 판단. 급수 상태가 바뀌면 [WATER] 로그
 * 반환값: 이번 호출에서 측정했으면 true (측정 주기 로그 출력 시점)
 */
static bool watering_task(uint32_t now_ms)
{
  static uint32_t last_read_ms = 0;
  static bool     first_read   = true;
  static watering_state_t last_state = WATERING_IDLE;

  if (!first_read && (uint32_t)(now_ms - last_read_ms) < SOIL_READ_PERIOD_MS)
  {
    return false;
  }
  first_read = false;
  last_read_ms = now_ms;

  uint16_t raw = 0;
  latest.soil_status = soil_sensor_read(&raw, &latest.moisture);
  latest.soil_raw = raw;
  watering_update(latest.soil_status, latest.moisture, now_ms);

  watering_state_t state = watering_get_state();
  if (state != last_state)
  {
    printf("[WATER] %s -> %s\r\n", watering_state_str(last_state), watering_state_str(state));
    last_state = state;
  }
  return true;
}

/*
 * 보광 흐름 (FR-03, FR-06, FR-10)
 * LIGHT_READ_PERIOD_MS마다 조도 측정 → lighting 판단 → LED 출력. LED 상태가 바뀌면 [LIGHT] 로그
 * 조도 에러는 LED 상태만 유지하고 급수에는 영향 없음 (SR-02)
 */
static void lighting_task(uint32_t now_ms)
{
  static bool last_led_on = false;   /* led_init() 직후 OFF (SR-01) */

  if (!light_sensor_period_elapsed(now_ms))
  {
    return;
  }

  latest.light_status = light_sensor_read(&latest.lux);   /* 실패 시 lux는 이전값 유지 */
  lighting_update(latest.light_status, latest.lux);       /* 에러면 lux를 보지 않음 (FR-10) */

  bool led_on = led_is_on();
  if (led_on != last_led_on)
  {
    printf("[LIGHT] LED %s -> %s\r\n", last_led_on ? "ON" : "OFF", led_on ? "ON" : "OFF");
    last_led_on = led_on;
  }
}

/*
 * 측정 주기 로그 한 줄 (FR-07: 습도·조도·펌프·LED 상태)
 * 토양 측정 주기마다 출력하고, 조도는 가장 최근 측정값(LIGHT_READ_PERIOD_MS 이내)을 쓴다.
 * 사람이 보는 UART 출력용. SD카드에는 log_csv()가 같은 값을 CSV로 남긴다.
 */
static void log_print(uint32_t now_ms)
{
  printf("[LOG] t=%lu soil=%u%% raw=%u (%s) water=%s pump=%s lux=%u (%s) led=%s\r\n",
         (unsigned long)now_ms,
         (unsigned)latest.moisture, (unsigned)latest.soil_raw, app_status_str(latest.soil_status),
         watering_state_str(watering_get_state()), pump_is_running() ? "ON" : "OFF",
         (unsigned)latest.lux, app_status_str(latest.light_status),
         led_is_on() ? "ON" : "OFF");
}

/* 측정 주기 로그를 SD카드에 CSV 한 줄로 저장 (FR-07). 실패해도 제어는 계속 (FR-13) */
static void log_csv(uint32_t now_ms)
{
  char line[LOG_CSV_LINE_MAX];

  (void)snprintf(line, sizeof(line), "%lu,%u,%u,%s,%s,%s,%u,%s,%s",
                 (unsigned long)now_ms,
                 (unsigned)latest.moisture, (unsigned)latest.soil_raw, app_status_str(latest.soil_status),
                 watering_state_str(watering_get_state()), pump_is_running() ? "ON" : "OFF",
                 (unsigned)latest.lux, app_status_str(latest.light_status),
                 led_is_on() ? "ON" : "OFF");
  (void)sd_logger_write(line, now_ms);
}

/*
 * SD카드 복구 흐름 (FR-13)
 * 로깅 불가 상태면 주기적으로 재마운트. 상태가 바뀌면 [SD] 로그
 */
static void sd_task(uint32_t now_ms)
{
  static bool last_ready = true;   /* 부팅 때 카드가 없으면 첫 호출에서 로그가 나가도록 */

  /* 재마운트는 블로킹이 있어 펌프 OFF 시점을 늦출 수 있으므로 펌프가 꺼져 있을 때만 (FR-04) */
  if (!pump_is_running())
  {
    sd_logger_update(now_ms);
  }

  bool ready = sd_logger_is_ready();
  if (ready != last_ready)
  {
    printf("[SD] logging %s\r\n", ready ? "resumed" : "stopped");
    last_ready = ready;
  }
}
/* USER CODE END 0 */

/**
  * @brief  The application entry point.
  * @retval int
  */
int main(void)
{

  /* USER CODE BEGIN 1 */

  /* USER CODE END 1 */

  /* MCU Configuration--------------------------------------------------------*/

  /* Reset of all peripherals, Initializes the Flash interface and the Systick. */
  HAL_Init();

  /* USER CODE BEGIN Init */

  /* USER CODE END Init */

  /* Configure the system clock */
  SystemClock_Config();

  /* USER CODE BEGIN SysInit */

  /* USER CODE END SysInit */

  /* Initialize all configured peripherals */
  MX_GPIO_Init();
  MX_USART2_UART_Init();
  MX_ADC1_Init();
  MX_I2C1_Init();
  MX_SPI2_Init();
  MX_FATFS_Init();
  /* USER CODE BEGIN 2 */
  /* SR-01: 다른 초기화보다 먼저 펌프·LED OFF 확정 */
  pump_init();
  led_init();

  uart_printf_init();
  printf("\r\n[BOOT] plant monitor start\r\n");

  if (soil_sensor_init() != APP_OK)
  {
    printf("[SOIL] init failed\r\n");   /* 측정 실패는 watering이 SENSOR_ERROR로 처리 (SR-02) */
  }
  watering_init();

  if (light_sensor_init(HAL_GetTick()) != APP_OK)
  {
    printf("[LIGHT] init failed\r\n");  /* 측정 실패는 lighting이 LED 상태 유지로 처리 (FR-10) */
  }
  lighting_init();

  /* 카드가 없어도 부팅은 계속 (FR-13). 블로킹이 있어 watchdog_start보다 먼저 */
  app_status_t sd_status = sd_logger_init(LOG_CSV_HEADER, HAL_GetTick());
  printf("[SD] init %s\r\n", app_status_str(sd_status));

  /* 리셋 원인 확인 + 연속 IWDG 리셋 횟수 갱신 (watchdog_start보다 먼저) */
  watchdog_check_reset_cause();
  if (watchdog_was_iwdg_reset())
  {
    printf("[WDG] IWDG reset detected\r\n");
  }
  printf("[WDG] IWDG reset count: %lu\r\n", watchdog_get_reset_count());
  if (watchdog_is_reset_limit_reached())
  {
    /* TODO: 안전 모드 동작 미정 (팀 논의 필요) */
    printf("[WDG] reset limit reached\r\n");
  }

  /* 모든 초기화가 끝난 뒤 IWDG 시작 (이후 약 2초 안에 kick 필요) */
  watchdog_start();
  printf("[WDG] IWDG started\r\n");
  /* USER CODE END 2 */

  /* Infinite loop */
  /* USER CODE BEGIN WHILE */
  while (1)
  {
    /* USER CODE END WHILE */

    /* USER CODE BEGIN 3 */
    uint32_t now_ms = HAL_GetTick();

    /* 펌프 OFF 타이밍은 매 루프 확인 (FR-04, PUMP_MAX_ON_MS 상한) */
    pump_update(now_ms);
    bool measured = watering_task(now_ms);
    lighting_task(now_ms);

    /* 측정 주기마다 로그 한 줄 (FR-07) */
    if (measured)
    {
      log_print(now_ms);
      log_csv(now_ms);
    }
    sd_task(now_ms);

    /* 워치독 리프레시: 루프가 2초 이상 멈추면 IWDG 리셋 발생 */
    watchdog_kick();
    /* 1시간 정상 동작 시 연속 리셋 횟수 초기화 */
    watchdog_check_stable_time();
  }
  /* USER CODE END 3 */
}

/**
  * @brief System Clock Configuration
  * @retval None
  */
void SystemClock_Config(void)
{
  RCC_OscInitTypeDef RCC_OscInitStruct = {0};
  RCC_ClkInitTypeDef RCC_ClkInitStruct = {0};

  /** Configure the main internal regulator output voltage
  */
  __HAL_RCC_PWR_CLK_ENABLE();
  __HAL_PWR_VOLTAGESCALING_CONFIG(PWR_REGULATOR_VOLTAGE_SCALE1);

  /** Initializes the RCC Oscillators according to the specified parameters
  * in the RCC_OscInitTypeDef structure.
  */
  RCC_OscInitStruct.OscillatorType = RCC_OSCILLATORTYPE_LSI|RCC_OSCILLATORTYPE_HSE;
  RCC_OscInitStruct.HSEState = RCC_HSE_BYPASS;
  RCC_OscInitStruct.LSIState = RCC_LSI_ON;
  RCC_OscInitStruct.PLL.PLLState = RCC_PLL_ON;
  RCC_OscInitStruct.PLL.PLLSource = RCC_PLLSOURCE_HSE;
  RCC_OscInitStruct.PLL.PLLM = 4;
  RCC_OscInitStruct.PLL.PLLN = 100;
  RCC_OscInitStruct.PLL.PLLP = RCC_PLLP_DIV2;
  RCC_OscInitStruct.PLL.PLLQ = 4;
  if (HAL_RCC_OscConfig(&RCC_OscInitStruct) != HAL_OK)
  {
    Error_Handler();
  }

  /** Initializes the CPU, AHB and APB buses clocks
  */
  RCC_ClkInitStruct.ClockType = RCC_CLOCKTYPE_HCLK|RCC_CLOCKTYPE_SYSCLK
                              |RCC_CLOCKTYPE_PCLK1|RCC_CLOCKTYPE_PCLK2;
  RCC_ClkInitStruct.SYSCLKSource = RCC_SYSCLKSOURCE_PLLCLK;
  RCC_ClkInitStruct.AHBCLKDivider = RCC_SYSCLK_DIV1;
  RCC_ClkInitStruct.APB1CLKDivider = RCC_HCLK_DIV2;
  RCC_ClkInitStruct.APB2CLKDivider = RCC_HCLK_DIV1;

  if (HAL_RCC_ClockConfig(&RCC_ClkInitStruct, FLASH_LATENCY_3) != HAL_OK)
  {
    Error_Handler();
  }
}

/* USER CODE BEGIN 4 */

/* USER CODE END 4 */

/**
  * @brief  This function is executed in case of error occurrence.
  * @retval None
  */
void Error_Handler(void)
{
  /* USER CODE BEGIN Error_Handler_Debug */
  /* User can add his own implementation to report the HAL error return state */
  __disable_irq();
  while (1)
  {
  }
  /* USER CODE END Error_Handler_Debug */
}
#ifdef USE_FULL_ASSERT
/**
  * @brief  Reports the name of the source file and the source line number
  *         where the assert_param error has occurred.
  * @param  file: pointer to the source file name
  * @param  line: assert_param error line source number
  * @retval None
  */
void assert_failed(uint8_t *file, uint32_t line)
{
  /* USER CODE BEGIN 6 */
  /* User can add his own implementation to report the file name and line number,
     ex: printf("Wrong parameters value: file %s on line %d\r\n", file, line) */
  /* USER CODE END 6 */
}
#endif /* USE_FULL_ASSERT */
