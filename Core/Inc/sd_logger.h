/*
 * sd_logger.h
 *
 * SD카드 CSV 로깅 (FR-07) + 카드 이상 시 자동 복구 (FR-13)
 * SD_LOG_FILE 하나에 이어쓰기하고, 파일이 비어 있을 때만 헤더를 한 번 쓴다
 *
 * SD카드가 없거나 고장 나도 에러만 반환하고 멈추지 않는다. 제어(급수·보광)는 계속 동작하고,
 * 그동안의 로그 줄은 버린다 (UART 로그로는 계속 나감)
 */

#ifndef INC_SD_LOGGER_H_
#define INC_SD_LOGGER_H_

#include <stdint.h>
#include <stdbool.h>
#include "app_status.h"

/**
 * @brief  마운트 + 로그 파일 열기
 * @note   MX_SPI2_Init(), MX_FATFS_Init() 이후에 한 번만 호출. IWDG 시작 전에 부르는 것을 권장
 * @param  csv_header: CSV 첫 줄 (줄바꿈 제외). 계속 참조하므로 문자열 상수를 넘길 것
 * @param  now_ms: 현재 시각 (HAL_GetTick() 값을 호출자가 넘김)
 * @retval APP_OK: 로깅 가능
 *         APP_ERR_NOT_READY: 카드 없음 또는 응답 없음
 *         APP_ERR_COMM: 파일 시스템 이상 (FAT32가 아님 등) 또는 읽기·쓰기 실패
 */
app_status_t sd_logger_init(const char *csv_header, uint32_t now_ms);

/**
 * @brief  로깅 불가 상태이면 SD_RETRY_PERIOD_MS마다 다시 마운트 (FR-13)
 * @note   while 루프에서 호출. 정상 상태이거나 주기 전이면 바로 반환.
 *         재시도 중에는 카드 초기화만큼 블로킹되므로 펌프가 꺼져 있을 때만 부를 것 (FR-04)
 */
void sd_logger_update(uint32_t now_ms);

/**
 * @brief  CSV 한 줄 추가 (줄바꿈은 이 함수가 붙임)
 * @note   SD_SYNC_LINES줄마다 카드에 확정 저장(f_sync). 그 전에 전원이 꺼지면 최대 그만큼 유실됨
 * @retval APP_OK: 성공, APP_ERR_NOT_READY: 로깅 불가 상태, APP_ERR_COMM: 쓰기 실패
 */
app_status_t sd_logger_write(const char *line, uint32_t now_ms);

/**
 * @brief  현재 로깅 가능한 상태인지
 */
bool sd_logger_is_ready(void);

#endif /* INC_SD_LOGGER_H_ */
