/*
 * sd_spi.c
 *
 * SD카드 SPI 모드 저수준 드라이버 (FR-07)
 * 하드웨어: SPI2 (PB13 SCK, PB14 MISO, PB15 MOSI), CS = PB12 (SD_CS, 소프트웨어 제어)
 * SPI 설정은 CubeMX의 hspi2를 그대로 쓰고, 속도(분주비)만 이 파일에서 바꾼다
 *
 * 초기화 순서 (SD 규격 Physical Layer, SPI 모드):
 *   CS High로 74클록 이상 → CMD0(IDLE) → CMD8(전압 확인, v2 카드 구분)
 *   → ACMD41(초기화 완료까지 반복) → CMD58(OCR, SDHC 여부) → [SDSC만] CMD16(블록 512)
 */

#include "sd_spi.h"
#include "main.h"     /* SD_CS_Pin / SD_CS_GPIO_Port */
#include "spi.h"      /* hspi2 */
#include "config.h"   /* SD_INIT_TIMEOUT_MS, SD_RW_TIMEOUT_MS, SD_SPI_FAST_PRESCALER */

/* SD 명령 번호 (규격 고정값). ACMD는 CMD55를 먼저 보내야 해서 표시 비트를 붙인다 */
#define SD_ACMD_FLAG    0x80U
#define CMD0            0U                    /* GO_IDLE_STATE: SPI 모드 진입 */
#define CMD8            8U                    /* SEND_IF_COND: 전압 확인 (v2 카드만 응답) */
#define CMD16           16U                   /* SET_BLOCKLEN: SDSC 블록 크기 512 고정 */
#define CMD17           17U                   /* READ_SINGLE_BLOCK */
#define CMD24           24U                   /* WRITE_BLOCK */
#define CMD55           55U                   /* APP_CMD: 다음 명령이 ACMD임을 알림 */
#define CMD58           58U                   /* READ_OCR: CCS 비트로 SDHC 여부 확인 */
#define ACMD41          (SD_ACMD_FLAG | 41U)  /* SD_SEND_OP_COND: 카드 초기화 시작 */

/* R1 응답 비트 */
#define R1_READY            0x00U
#define R1_IDLE             0x01U
#define R1_ILLEGAL_CMD      0x04U
#define R1_NO_RESPONSE      0xFFU   /* 응답 대기 중 MSB가 계속 1 (카드 없음·배선 문제) */

/* 데이터 토큰과 응답 */
#define TOKEN_START_BLOCK   0xFEU   /* 단일 블록 읽기·쓰기 시작 토큰 */
#define DATA_RESP_MASK      0x1FU
#define DATA_RESP_ACCEPTED  0x05U   /* 쓰기 데이터 수신 OK */

#define CMD8_ARG            0x000001AAU   /* 2.7~3.6V, 확인 패턴 0xAA */
#define ACMD41_HCS          (1UL << 30)   /* 호스트가 SDHC/SDXC 지원함을 알림 */
#define OCR_CCS_BIT         0x40U         /* OCR 첫 바이트의 CCS: 1이면 블록 주소 (SDHC/SDXC) */

#define SD_POWERUP_BYTES    10U   /* 0xFF 10바이트 = 80클록 (규격 최소 74클록) */
#define SD_CMD0_RETRY       10U   /* CMD0 재시도 (카드가 이전 동작 중이면 첫 시도는 실패할 수 있음) */
#define SD_R1_POLL_BYTES    10U   /* 명령 후 R1 응답까지 최대 8바이트 (여유 포함) */
#define SD_INIT_PRESCALER   SPI_BAUDRATEPRESCALER_128   /* APB1 50MHz / 128 = 약 390kHz (초기화는 400kHz 이하) */
#define SPI_BYTE_TIMEOUT_MS 10U   /* HAL SPI 1회 전송 타임아웃 (튜닝 값 아님) */

/* static 전역: 이 파일 안에서만 보이는 카드 상태 */
static bool is_ready      = false;  /* 초기화 성공 후 true, 통신 실패 시 false */
static bool is_block_addr = false;  /* true: SDHC/SDXC(블록 번호 주소), false: SDSC(바이트 주소) */

/* ---- SPI 저수준 ---- */

/* 1바이트 주고받기. SPI는 보내는 동시에 받으므로 읽을 때는 0xFF를 보낸다 */
static uint8_t spi_xfer(uint8_t tx)
{
    uint8_t rx = 0xFFU;
    if (HAL_SPI_TransmitReceive(&hspi2, &tx, &rx, 1, SPI_BYTE_TIMEOUT_MS) != HAL_OK)
    {
        return 0xFFU;   /* HAL 실패는 "응답 없음"과 같게 처리 → 상위에서 타임아웃·에러로 판정 */
    }
    return rx;
}

static void spi_set_prescaler(uint32_t prescaler)
{
    hspi2.Init.BaudRatePrescaler = prescaler;
    (void)HAL_SPI_Init(&hspi2);   /* 이미 초기화된 핸들이라 MspInit(핀 설정)은 다시 하지 않고 CR1만 갱신 */
}

static void cs_select(void)
{
    HAL_GPIO_WritePin(SD_CS_GPIO_Port, SD_CS_Pin, GPIO_PIN_RESET);
}

/* CS를 올린 뒤 클록 8개를 더 보내야 카드가 MISO를 놓는다 */
static void cs_deselect(void)
{
    HAL_GPIO_WritePin(SD_CS_GPIO_Port, SD_CS_Pin, GPIO_PIN_SET);
    (void)spi_xfer(0xFFU);
}

/* 카드가 바쁨(MISO Low) 상태를 벗어날 때까지 대기. 경과 비교는 now - start 형태 (tick 오버플로 대응) */
static bool wait_ready(uint32_t timeout_ms)
{
    uint32_t start = HAL_GetTick();
    do
    {
        if (spi_xfer(0xFFU) == 0xFFU)
        {
            return true;
        }
    } while ((uint32_t)(HAL_GetTick() - start) < timeout_ms);
    return false;
}

/*
 * 명령 전송 후 R1 응답 반환 (CS는 Low로 남겨 둠 → 호출자가 데이터 처리 후 cs_deselect)
 * 응답이 없으면 R1_NO_RESPONSE
 */
static uint8_t send_cmd(uint8_t cmd, uint32_t arg)
{
    if ((cmd & SD_ACMD_FLAG) != 0U)
    {
        cmd &= (uint8_t)~SD_ACMD_FLAG;
        uint8_t r1 = send_cmd(CMD55, 0U);
        if (r1 > R1_IDLE)
        {
            return r1;
        }
    }

    cs_deselect();
    cs_select();

    /* CMD0은 카드 상태를 모르는 시점이라 바쁨 대기를 하지 않는다 */
    if ((cmd != CMD0) && !wait_ready(SD_RW_TIMEOUT_MS))
    {
        return R1_NO_RESPONSE;
    }

    /* SPI 모드에서 CRC는 CMD0·CMD8만 검사됨. 나머지는 끝 비트 1만 맞춤 */
    uint8_t crc = 0x01U;
    if (cmd == CMD0)
    {
        crc = 0x95U;
    }
    else if (cmd == CMD8)
    {
        crc = 0x87U;
    }

    (void)spi_xfer((uint8_t)(0x40U | cmd));
    (void)spi_xfer((uint8_t)(arg >> 24));
    (void)spi_xfer((uint8_t)(arg >> 16));
    (void)spi_xfer((uint8_t)(arg >> 8));
    (void)spi_xfer((uint8_t)arg);
    (void)spi_xfer(crc);

    /* R1은 MSB가 0인 첫 바이트 */
    uint8_t r1 = R1_NO_RESPONSE;
    for (uint8_t i = 0U; i < SD_R1_POLL_BYTES; i++)
    {
        r1 = spi_xfer(0xFFU);
        if ((r1 & 0x80U) == 0U)
        {
            break;
        }
    }
    return r1;
}

/* R3·R7 응답의 뒤쪽 4바이트 (OCR 또는 CMD8 에코) */
static void read_trailer(uint8_t out[4])
{
    for (uint8_t i = 0U; i < 4U; i++)
    {
        out[i] = spi_xfer(0xFFU);
    }
}

/* 초기화 실패 공통 처리: CS 해제, 상태 초기화 */
static app_status_t init_fail(app_status_t status)
{
    cs_deselect();
    is_ready = false;
    return status;
}

/* ---- 공개 함수 ---- */

app_status_t sd_spi_init(void)
{
    uint8_t trailer[4];
    uint8_t r1 = R1_NO_RESPONSE;

    is_ready = false;
    spi_set_prescaler(SD_INIT_PRESCALER);

    /* 1단계: CS High로 74클록 이상 → 카드가 SD 모드에서 깨어남 */
    HAL_GPIO_WritePin(SD_CS_GPIO_Port, SD_CS_Pin, GPIO_PIN_SET);
    for (uint8_t i = 0U; i < SD_POWERUP_BYTES; i++)
    {
        (void)spi_xfer(0xFFU);
    }

    /* 2단계: CMD0 → IDLE 응답이면 SPI 모드 진입 성공 */
    for (uint8_t i = 0U; (i < SD_CMD0_RETRY) && (r1 != R1_IDLE); i++)
    {
        r1 = send_cmd(CMD0, 0U);
    }
    if (r1 != R1_IDLE)
    {
        return init_fail(APP_ERR_NOT_READY);   /* 카드 없음 또는 배선 문제 */
    }

    /* 3단계: CMD8 → 응답하면 v2 카드 (SDHC 가능), ILLEGAL이면 v1 카드 */
    uint32_t acmd41_arg = 0U;
    bool is_v2 = false;
    r1 = send_cmd(CMD8, CMD8_ARG);
    if (r1 == R1_IDLE)
    {
        read_trailer(trailer);
        if ((trailer[2] != 0x01U) || (trailer[3] != 0xAAU))
        {
            return init_fail(APP_ERR_COMM);   /* 전압 범위 불일치 또는 응답 깨짐 */
        }
        is_v2 = true;
        acmd41_arg = ACMD41_HCS;
    }
    else if ((r1 & R1_ILLEGAL_CMD) == 0U)
    {
        return init_fail(APP_ERR_COMM);
    }

    /* 4단계: ACMD41을 READY(0x00)가 될 때까지 반복 (카드 내부 초기화, 보통 수백 ms) */
    uint32_t start = HAL_GetTick();
    do
    {
        r1 = send_cmd(ACMD41, acmd41_arg);
    } while ((r1 == R1_IDLE) && ((uint32_t)(HAL_GetTick() - start) < SD_INIT_TIMEOUT_MS));

    if (r1 == R1_IDLE)
    {
        return init_fail(APP_ERR_TIMEOUT);
    }
    if (r1 != R1_READY)
    {
        return init_fail(APP_ERR_COMM);   /* MMC 등 지원하지 않는 카드 */
    }

    /* 5단계: v2 카드는 OCR의 CCS로 주소 방식 확인 */
    is_block_addr = false;
    if (is_v2)
    {
        if (send_cmd(CMD58, 0U) != R1_READY)
        {
            return init_fail(APP_ERR_COMM);
        }
        read_trailer(trailer);
        is_block_addr = ((trailer[0] & OCR_CCS_BIT) != 0U);
    }

    /* 6단계: SDSC(바이트 주소)는 블록 크기를 512로 고정 */
    if (!is_block_addr && (send_cmd(CMD16, SD_BLOCK_SIZE) != R1_READY))
    {
        return init_fail(APP_ERR_COMM);
    }

    cs_deselect();
    spi_set_prescaler(SD_SPI_FAST_PRESCALER);
    is_ready = true;
    return APP_OK;
}

bool sd_spi_is_ready(void)
{
    return is_ready;
}

/* SDHC/SDXC는 블록 번호, SDSC는 바이트 주소 */
static uint32_t to_card_addr(uint32_t block)
{
    return is_block_addr ? block : (block * SD_BLOCK_SIZE);
}

static app_status_t read_one_block(uint8_t *buf, uint32_t block)
{
    if (send_cmd(CMD17, to_card_addr(block)) != R1_READY)
    {
        return APP_ERR_COMM;
    }

    /* 데이터 시작 토큰 대기 */
    uint8_t token = 0xFFU;
    uint32_t start = HAL_GetTick();
    do
    {
        token = spi_xfer(0xFFU);
    } while ((token == 0xFFU) && ((uint32_t)(HAL_GetTick() - start) < SD_RW_TIMEOUT_MS));

    if (token == 0xFFU)
    {
        return APP_ERR_TIMEOUT;
    }
    if (token != TOKEN_START_BLOCK)
    {
        return APP_ERR_COMM;   /* 에러 토큰 (주소 범위 밖 등) */
    }

    for (uint32_t i = 0U; i < SD_BLOCK_SIZE; i++)
    {
        buf[i] = spi_xfer(0xFFU);
    }
    (void)spi_xfer(0xFFU);   /* CRC 2바이트 (SPI 모드 기본은 CRC 검사 안 함) */
    (void)spi_xfer(0xFFU);
    return APP_OK;
}

static app_status_t write_one_block(const uint8_t *buf, uint32_t block)
{
    if (send_cmd(CMD24, to_card_addr(block)) != R1_READY)
    {
        return APP_ERR_COMM;
    }

    (void)spi_xfer(0xFFU);   /* 명령과 데이터 사이 1바이트 간격 */
    (void)spi_xfer(TOKEN_START_BLOCK);
    if (HAL_SPI_Transmit(&hspi2, (uint8_t *)buf, SD_BLOCK_SIZE, SD_RW_TIMEOUT_MS) != HAL_OK)
    {
        return APP_ERR_COMM;
    }
    (void)spi_xfer(0xFFU);   /* 더미 CRC 2바이트 */
    (void)spi_xfer(0xFFU);

    if ((spi_xfer(0xFFU) & DATA_RESP_MASK) != DATA_RESP_ACCEPTED)
    {
        return APP_ERR_COMM;
    }

    /* 카드 내부 기록이 끝날 때까지 대기 (MISO Low = 바쁨) */
    return wait_ready(SD_RW_TIMEOUT_MS) ? APP_OK : APP_ERR_TIMEOUT;
}

app_status_t sd_spi_read_blocks(uint8_t *buf, uint32_t block, uint32_t count)
{
    if (!is_ready)
    {
        return APP_ERR_NOT_READY;
    }

    app_status_t status = APP_OK;
    for (uint32_t i = 0U; (i < count) && (status == APP_OK); i++)
    {
        status = read_one_block(buf + (i * SD_BLOCK_SIZE), block + i);
        cs_deselect();
    }

    if (status != APP_OK)
    {
        is_ready = false;   /* 카드 분리 가능성 → 상위(FatFs)는 재초기화 필요 (FR-13) */
    }
    return status;
}

app_status_t sd_spi_write_blocks(const uint8_t *buf, uint32_t block, uint32_t count)
{
    if (!is_ready)
    {
        return APP_ERR_NOT_READY;
    }

    app_status_t status = APP_OK;
    for (uint32_t i = 0U; (i < count) && (status == APP_OK); i++)
    {
        status = write_one_block(buf + (i * SD_BLOCK_SIZE), block + i);
        cs_deselect();
    }

    if (status != APP_OK)
    {
        is_ready = false;
    }
    return status;
}

app_status_t sd_spi_sync(void)
{
    if (!is_ready)
    {
        return APP_ERR_NOT_READY;
    }

    cs_select();
    bool ready = wait_ready(SD_RW_TIMEOUT_MS);
    cs_deselect();
    return ready ? APP_OK : APP_ERR_TIMEOUT;
}
