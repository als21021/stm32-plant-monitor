#ifndef CONFIG_H
#define CONFIG_H

/*
 * 튜닝 값은 전부 이 파일에서만 관리한다.
 * 이름은 요구사항 명세서 v1.1 기준. (TBD) 표시는 실측 전 임시값.
 * 명세서에 이름이 없는 항목은 [명세서 미정] 표시 — 회의에서 확정 후 명세서에 반영.
 */

/* ---- 실행 주기 (ms) ---- */
#define SOIL_READ_PERIOD_MS        1000U   /* FR-01 (TBD, 가정 1000ms) */
#define LIGHT_READ_PERIOD_MS       1000U   /* FR-03 */

/* ---- 조도 센서 ---- */
#define LIGHT_I2C_ADDR             (0x23U << 1)  /* ADDR 핀 GND/floating=0x23, VCC=0x5C. HAL은 1비트 shift 필요 */
#define LIGHT_I2C_TIMEOUT_MS       100U          /* I2C 통신 타임아웃 */
#define LIGHT_MEASURE_WAIT_MS      180U          /* 측정 시작 후 첫 값 대기 (센서 최대 약 180ms) */

/* ---- 토양 센서 ---- */
#define SOIL_MOVING_AVG_COUNT      12U     /* FR-01 12회 이동평균 */
#define SOIL_RAW_DRY               3185U   /* FR-02 건조(공기 중) 기준 (2026-10-14 실측, 3.3V, PA0 680kΩ 풀다운) */
#define SOIL_RAW_WET               1210U   /* FR-02 침수(물 속) 기준 (2026-10-14 실측, 3.3V, PA0 680kΩ 풀다운) */
#define SOIL_RAW_MARGIN            200U    /* FR-11, SR-02 이상 판정 마진 (TBD) */

/* ---- 급수 ---- */
#define SOIL_LOW_THRESHOLD         30U     /* FR-04 급수 하한 습도(%) (TBD) */
#define PUMP_ON_MS                 3000U   /* FR-04 1회 급수 시간 (TBD: 유량 실측) */
#define PUMP_MAX_ON_MS             10000U  /* FR-04 안전 상한 */
#define SOAK_WAIT_MS               60000U  /* FR-05, FR-12 흡수 대기 시간 (TBD) */
#define PUMP_MAX_COUNT_PER_HOUR    5U      /* SR-03 (TBD) */
#define WATER_FAIL_MIN_RISE        5U      /* FR-12 습도 상승 기준(%) (TBD) */
#define WATER_FAIL_MAX_COUNT       3U      /* FR-12 연속 실패 N (TBD) */

/* ---- 보광 (FR-06: ON 임계 < OFF 임계) ---- */
#define LIGHT_ON_LUX               250U    /* 이 값 미만이면 LED ON (TBD) */
#define LIGHT_OFF_LUX              350U    /* 이 값 초과면 LED OFF (TBD) */

/* ---- SD카드 (FR-07, FR-13) ---- */
#define SD_INIT_TIMEOUT_MS         1000U   /* ACMD41 카드 준비 대기 상한 (규격 권장 1초) [명세서 미정] */
#define SD_RW_TIMEOUT_MS           500U    /* 블록 읽기·쓰기 응답·바쁨 대기 상한 (규격: 읽기 100ms, 쓰기 250~500ms) [명세서 미정] */
#define SD_SPI_FAST_PRESCALER      SPI_BAUDRATEPRESCALER_8   /* 초기화 후 SPI 속도: APB1 50MHz / 8 = 6.25MHz (TBD: 브레드보드 배선 안정성 확인) */
#define SD_LOG_FILE                "LOG.CSV"   /* 로그 파일 이름 (LFN 미사용이라 8.3 형식만 가능) [명세서 미정] */
#define SD_SYNC_LINES              10U     /* 이 줄 수마다 카드에 확정 저장(f_sync) [명세서 미정] */
#define SD_RETRY_PERIOD_MS         10000U  /* FR-13 카드 이상 시 재마운트 시도 주기 [명세서 미정] */

/* ---- 통신 ---- */
#define MAX_RETRY                  3U      /* FR-08 I2C 재시도 횟수 (TBD) */

/* ---- 워치독 ---- */
#define IWDG_RESET_LIMIT           3U                       /* 연속 IWDG 리셋 허용 횟수 N [명세서 미정] */
#define IWDG_RESET_CLEAR_MS        (60UL * 60UL * 1000UL)   /* 1시간 정상 동작 시 리셋 횟수 초기화 [명세서 미정] */

/* ---- 하드웨어 극성 ---- */
#define PUMP_RELAY_ACTIVE_LOW      1       /* SR-01 Low 트리거 확인(S8550 PNP), PA8 오픈 드레인 + 5V 풀업 */
#define GROW_LED_ACTIVE_LOW        0       /* SR-01 PA9 푸시풀, High=ON 가정 (TBD: LED 회로 확정 후 확인) */

#endif /* CONFIG_H */
