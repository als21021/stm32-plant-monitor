/*
 * sd_logger.c
 *
 * SD카드 CSV 로깅 (FR-07, FR-13)
 * FatFs 함수만 사용하고, SPI·카드 명령은 user_diskio.c → sd_spi.c가 처리한다
 */

#include "sd_logger.h"
#include <string.h>
#include "fatfs.h"    /* USERFatFS, USERFile, USERPath, USER_Driver */
#include "config.h"   /* SD_LOG_FILE, SD_SYNC_LINES, SD_RETRY_PERIOD_MS */

#define LINE_END    "\r\n"   /* 엑셀·메모장 호환 */

static bool        is_ready       = false;  /* 파일이 열려 있어 쓸 수 있는 상태 */
static const char *header         = "";
static uint32_t    last_try_ms    = 0U;     /* 마지막 마운트 시도 또는 실패 시각 */
static uint32_t    unsynced_lines = 0U;

/* 한 줄 쓰기. 쓴 길이가 모자라면(카드 가득 참) 실패로 본다 */
static bool put_line(const char *line)
{
    const UINT len     = (UINT)strlen(line);
    const UINT end_len = (UINT)strlen(LINE_END);
    UINT written = 0U;

    if ((f_write(&USERFile, line, len, &written) != FR_OK) || (written != len))
    {
        return false;
    }
    return (f_write(&USERFile, LINE_END, end_len, &written) == FR_OK) && (written == end_len);
}

/* 실패 공통 처리: 마운트를 해제해 열린 파일 정보까지 버린다. f_close는 카드에 다시 쓰려 하므로 부르지 않음 */
static app_status_t fail(app_status_t status, uint32_t now_ms)
{
    (void)f_mount(NULL, USERPath, 0);
    is_ready = false;
    last_try_ms = now_ms;
    return status;
}

static app_status_t open_log(uint32_t now_ms)
{
    /*
     * ST의 disk_initialize()는 한 번 성공하면 다시 카드를 초기화하지 않는다.
     * 뺐다 꽂은 카드는 재초기화가 필요하므로, 드라이버를 다시 링크해 그 표시를 지운다 (FR-13)
     */
    (void)FATFS_UnLinkDriver(USERPath);
    if (FATFS_LinkDriver(&USER_Driver, USERPath) != 0U)
    {
        return fail(APP_ERR_COMM, now_ms);
    }

    FRESULT res = f_mount(&USERFatFS, USERPath, 1);
    if (res != FR_OK)
    {
        return fail((res == FR_NOT_READY) ? APP_ERR_NOT_READY : APP_ERR_COMM, now_ms);
    }

    /* FA_OPEN_APPEND: 없으면 만들고, 있으면 끝으로 이동 */
    if (f_open(&USERFile, SD_LOG_FILE, FA_WRITE | FA_OPEN_APPEND) != FR_OK)
    {
        return fail(APP_ERR_COMM, now_ms);
    }

    if (f_size(&USERFile) == 0U)
    {
        if (!put_line(header) || (f_sync(&USERFile) != FR_OK))
        {
            return fail(APP_ERR_COMM, now_ms);
        }
    }

    unsynced_lines = 0U;
    is_ready = true;
    return APP_OK;
}

app_status_t sd_logger_init(const char *csv_header, uint32_t now_ms)
{
    header = csv_header;
    return open_log(now_ms);
}

void sd_logger_update(uint32_t now_ms)
{
    if (is_ready || ((uint32_t)(now_ms - last_try_ms) < SD_RETRY_PERIOD_MS))
    {
        return;
    }
    (void)open_log(now_ms);   /* 실패하면 다음 주기에 다시 시도. 결과는 sd_logger_is_ready()로 확인 */
}

app_status_t sd_logger_write(const char *line, uint32_t now_ms)
{
    if (!is_ready)
    {
        return APP_ERR_NOT_READY;
    }
    if (!put_line(line))
    {
        return fail(APP_ERR_COMM, now_ms);
    }

    unsynced_lines++;
    if (unsynced_lines >= SD_SYNC_LINES)
    {
        if (f_sync(&USERFile) != FR_OK)
        {
            return fail(APP_ERR_COMM, now_ms);
        }
        unsynced_lines = 0U;
    }
    return APP_OK;
}

bool sd_logger_is_ready(void)
{
    return is_ready;
}
