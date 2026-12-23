/*
 * sd_spi.h
 *
 * SD카드 SPI 모드 저수준 드라이버 (SPI2, CS = PB12)
 * 512바이트 블록 단위 읽기·쓰기만 제공하고, 파일 시스템(FatFs)은 이 위에 올린다 (FR-07)
 * FatFs의 user_diskio.c는 이 파일의 함수만 호출한다
 *
 * 블로킹 시간 (NFR-04 참고):
 * - sd_spi_init(): 카드 준비까지 최대 SD_INIT_TIMEOUT_MS
 * - 블록 읽기·쓰기: 블록당 최대 SD_RW_TIMEOUT_MS
 * 둘 다 IWDG 타임아웃(약 2초)보다 짧게 유지한다
 */

#ifndef INC_SD_SPI_H_
#define INC_SD_SPI_H_

#include <stdint.h>
#include <stdbool.h>
#include "app_status.h"

#define SD_BLOCK_SIZE   512U   /* SD카드 블록(섹터) 크기 (규격 고정값) */

/**
 * @brief  카드 초기화 (전원 인가 클록 → CMD0 → CMD8 → ACMD41 → CMD58)
 * @note   MX_SPI2_Init() 이후 호출. 저속(/128, 약 390kHz)으로 초기화한 뒤
 *         성공하면 SPI 속도를 올린다. 카드를 다시 꽂았을 때도 이 함수로 재초기화한다
 * @retval APP_OK: 성공
 *         APP_ERR_NOT_READY: 카드 응답 없음 (카드 없음, 배선 확인)
 *         APP_ERR_TIMEOUT: 카드 준비(ACMD41) 시간 초과
 *         APP_ERR_COMM: 지원하지 않는 카드이거나 응답 이상
 */
app_status_t sd_spi_init(void);

/**
 * @brief  초기화가 끝나 읽기·쓰기가 가능한 상태인지
 * @note   읽기·쓰기 중 통신 실패가 나면 false로 바뀐다 (카드 분리 가능성, FR-13)
 */
bool sd_spi_is_ready(void);

/**
 * @brief  블록 읽기
 * @param  buf: SD_BLOCK_SIZE * count 바이트 이상
 * @param  block: 시작 블록 번호 (LBA)
 * @param  count: 읽을 블록 수
 * @retval APP_OK, APP_ERR_NOT_READY(초기화 전), APP_ERR_TIMEOUT, APP_ERR_COMM
 */
app_status_t sd_spi_read_blocks(uint8_t *buf, uint32_t block, uint32_t count);

/**
 * @brief  블록 쓰기 (카드 내부 기록 완료까지 기다린 뒤 반환)
 * @param  buf: SD_BLOCK_SIZE * count 바이트 이상
 * @param  block: 시작 블록 번호 (LBA)
 * @param  count: 쓸 블록 수
 * @retval APP_OK, APP_ERR_NOT_READY(초기화 전), APP_ERR_TIMEOUT, APP_ERR_COMM
 */
app_status_t sd_spi_write_blocks(const uint8_t *buf, uint32_t block, uint32_t count);

/**
 * @brief  카드가 내부 기록을 끝낼 때까지 대기 (FatFs CTRL_SYNC용)
 * @retval APP_OK, APP_ERR_NOT_READY, APP_ERR_TIMEOUT
 */
app_status_t sd_spi_sync(void);

#endif /* INC_SD_SPI_H_ */
