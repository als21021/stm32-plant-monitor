/*
 * sd_logger.c 호스트(PC) 단위 테스트
 * FatFs와 user_diskio.c는 실제 코드를 그대로 쓰고, sd_spi만 RAM 디스크(FAT32)로 바꿔 끼운다.
 * 실행: make -C test
 */
#include <stdio.h>
#include <stdint.h>
#include <stdbool.h>
#include <string.h>

#include "sd_logger.h"
#include "sd_spi.h"
#include "fatfs.h"
#include "config.h"

#define HEADER  "a,b,c"

/* ---- 가짜 sd_spi: RAM 디스크 ---- */
#define DISK_BLOCKS   70000U   /* 약 34MB. FAT32로 인식되는 최소 클러스터 수(65525)보다 크게 */
#define RESERVED      32U
#define FAT_BLOCKS    547U

static uint8_t disk[DISK_BLOCKS][SD_BLOCK_SIZE];
static bool card_present = true;
static bool card_ready   = false;
static int  init_calls   = 0;
static int  io_calls     = 0;
static int  writes_until_fail = -1;   /* 0이 되면 쓰기 실패 (-1: 실패 없음) */

app_status_t sd_spi_init(void)
{
    init_calls++;
    card_ready = card_present;
    return card_ready ? APP_OK : APP_ERR_NOT_READY;
}

bool sd_spi_is_ready(void) { return card_ready; }

static app_status_t disk_io(uint32_t block, uint32_t count)
{
    io_calls++;
    if (!card_ready) { return APP_ERR_NOT_READY; }
    if (!card_present || (block + count > DISK_BLOCKS)) { card_ready = false; return APP_ERR_COMM; }
    return APP_OK;
}

app_status_t sd_spi_read_blocks(uint8_t *buf, uint32_t block, uint32_t count)
{
    app_status_t s = disk_io(block, count);
    if (s == APP_OK) { memcpy(buf, disk[block], count * SD_BLOCK_SIZE); }
    return s;
}

app_status_t sd_spi_write_blocks(const uint8_t *buf, uint32_t block, uint32_t count)
{
    app_status_t s = disk_io(block, count);
    if (s != APP_OK) { return s; }
    if (writes_until_fail == 0) { card_ready = false; return APP_ERR_COMM; }
    if (writes_until_fail > 0) { writes_until_fail--; }
    memcpy(disk[block], buf, count * SD_BLOCK_SIZE);
    return APP_OK;
}

app_status_t sd_spi_sync(void) { return card_ready ? APP_OK : APP_ERR_NOT_READY; }

static void put16(uint8_t *p, uint32_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); }
static void put32(uint8_t *p, uint32_t v) { put16(p, v); put16(p + 2, v >> 16); }

/* 빈 FAT32 볼륨 만들기 (파티션 테이블 없음, 1섹터 클러스터) */
static void format_disk(void)
{
    memset(disk, 0, sizeof(disk));

    uint8_t *b = disk[0];
    b[0] = 0xEB; b[1] = 0x58; b[2] = 0x90;
    memcpy(b + 3, "MSDOS5.0", 8);
    put16(b + 11, SD_BLOCK_SIZE);
    b[13] = 1;                      /* 클러스터당 섹터 */
    put16(b + 14, RESERVED);
    b[16] = 2;                      /* FAT 개수 */
    b[21] = 0xF8;
    put32(b + 32, DISK_BLOCKS);
    put32(b + 36, FAT_BLOCKS);
    put32(b + 44, 2);               /* 루트 디렉터리 클러스터 */
    put16(b + 48, 1);               /* FSINFO 섹터 */
    memcpy(b + 82, "FAT32   ", 8);
    b[510] = 0x55; b[511] = 0xAA;

    uint8_t *f = disk[1];
    put32(f, 0x41615252); put32(f + 484, 0x61417272);
    put32(f + 488, 0xFFFFFFFF); put32(f + 492, 0xFFFFFFFF);
    f[510] = 0x55; f[511] = 0xAA;

    for (uint32_t i = 0; i < 2U; i++)
    {
        uint8_t *fat = disk[RESERVED + i * FAT_BLOCKS];
        put32(fat, 0x0FFFFFF8); put32(fat + 4, 0x0FFFFFFF); put32(fat + 8, 0x0FFFFFFF);
    }
}

/* ---- 간단한 assert ---- */
static int failures = 0;
static int checks = 0;

#define CHECK(cond) do { \
    checks++; \
    if (!(cond)) { failures++; printf("  FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); } \
} while (0)

/* 카드에 실제로 저장된 내용만 본다 (로거의 열린 파일과 무관하게 새로 마운트) */
static char content[65536];

static const char *read_log(void)
{
    static FATFS fs;
    static FIL f;
    UINT n = 0;

    content[0] = '\0';
    card_present = true;
    (void)sd_spi_init();
    if ((f_mount(&fs, USERPath, 1) == FR_OK) && (f_open(&f, SD_LOG_FILE, FA_READ) == FR_OK))
    {
        (void)f_read(&f, content, sizeof(content) - 1U, &n);
        content[n] = '\0';
    }
    (void)f_mount(NULL, USERPath, 0);
    return content;
}

static int count_str(const char *s, const char *needle)
{
    int n = 0;
    for (const char *p = strstr(s, needle); p != NULL; p = strstr(p + 1, needle)) { n++; }
    return n;
}

static void reset_all(void)
{
    format_disk();
    card_present = true;
    card_ready = false;
    writes_until_fail = -1;
    init_calls = 0;
    io_calls = 0;
}

static void write_lines(const char *line, uint32_t count, uint32_t now_ms)
{
    for (uint32_t i = 0; i < count; i++) { CHECK(sd_logger_write(line, now_ms) == APP_OK); }
}

/* FR-07: 새 파일이면 헤더부터, SD_SYNC_LINES줄마다 카드에 저장 */
static void test_header_and_sync(void)
{
    reset_all();
    CHECK(sd_logger_init(HEADER, 0) == APP_OK);
    CHECK(sd_logger_is_ready());
    write_lines("1,2,3", SD_SYNC_LINES, 0);

    const char *s = read_log();
    CHECK(strncmp(s, HEADER "\r\n1,2,3\r\n", strlen(HEADER) + 9U) == 0);
    CHECK(count_str(s, "1,2,3\r\n") == (int)SD_SYNC_LINES);
}

/* 재부팅 후 이어쓰기, 헤더는 한 번만 */
static void test_append_after_reboot(void)
{
    reset_all();
    CHECK(sd_logger_init(HEADER, 0) == APP_OK);
    write_lines("first", SD_SYNC_LINES, 0);
    CHECK(sd_logger_init(HEADER, 0) == APP_OK);
    write_lines("second", SD_SYNC_LINES, 0);

    const char *s = read_log();
    CHECK(count_str(s, HEADER) == 1);
    CHECK(count_str(s, "first\r\n") == (int)SD_SYNC_LINES);
    CHECK(count_str(s, "second\r\n") == (int)SD_SYNC_LINES);
}

/* FR-13: 카드 없이 부팅 → 에러만 반환, 주기 전에는 카드에 접근하지 않음, 꽂으면 복구 */
static void test_boot_without_card(void)
{
    reset_all();
    card_present = false;
    CHECK(sd_logger_init(HEADER, 1000) == APP_ERR_NOT_READY);
    CHECK(!sd_logger_is_ready());
    CHECK(sd_logger_write("x", 1000) == APP_ERR_NOT_READY);

    int before = init_calls;
    sd_logger_update(1000 + SD_RETRY_PERIOD_MS - 1U);
    CHECK(init_calls == before);
    sd_logger_update(1000 + SD_RETRY_PERIOD_MS);
    CHECK(init_calls == before + 1);
    CHECK(!sd_logger_is_ready());

    card_present = true;
    sd_logger_update(1000 + 2U * SD_RETRY_PERIOD_MS);
    CHECK(sd_logger_is_ready());
    write_lines("ok", SD_SYNC_LINES, 0);
    CHECK(count_str(read_log(), "ok\r\n") == (int)SD_SYNC_LINES);
}

/* FR-13: 동작 중 분리 → 쓰기 실패로 감지, 재장착하면 카드를 다시 초기화하고 이어쓰기 */
static void test_remove_and_reinsert(void)
{
    reset_all();
    CHECK(sd_logger_init(HEADER, 0) == APP_OK);
    write_lines("before", SD_SYNC_LINES, 0);

    card_present = false;
    app_status_t s = APP_OK;
    uint32_t tries = 0;
    while ((s == APP_OK) && (tries < 2U * SD_SYNC_LINES)) { s = sd_logger_write("lost", 5000); tries++; }
    CHECK(s == APP_ERR_COMM);
    CHECK(tries <= SD_SYNC_LINES);   /* 늦어도 다음 sync에서 감지 */
    CHECK(!sd_logger_is_ready());

    /* 분리 상태에서는 더 이상 카드에 접근하지 않음 */
    int io_before = io_calls;
    CHECK(sd_logger_write("lost", 5000) == APP_ERR_NOT_READY);
    CHECK(io_calls == io_before);

    card_present = true;
    int init_before = init_calls;
    sd_logger_update(5000 + SD_RETRY_PERIOD_MS);
    CHECK(init_calls == init_before + 1);
    CHECK(sd_logger_is_ready());
    write_lines("after", SD_SYNC_LINES, 0);

    const char *log = read_log();
    CHECK(count_str(log, HEADER) == 1);
    CHECK(count_str(log, "before\r\n") == (int)SD_SYNC_LINES);
    CHECK(count_str(log, "after\r\n") == (int)SD_SYNC_LINES);
}

/* 쓰기 도중 어느 지점에서 실패해도 복구 후 이전에 저장된 줄은 그대로 */
static void test_write_fail_at_any_point(void)
{
    for (int n = 0; n < 8; n++)
    {
        reset_all();
        CHECK(sd_logger_init(HEADER, 0) == APP_OK);
        write_lines("kept", SD_SYNC_LINES, 0);

        writes_until_fail = n;
        app_status_t s = APP_OK;
        for (uint32_t i = 0; (i < 200U) && (s == APP_OK); i++) { s = sd_logger_write("maybe", 0); }
        CHECK(s == APP_ERR_COMM);

        writes_until_fail = -1;
        sd_logger_update(SD_RETRY_PERIOD_MS);
        CHECK(sd_logger_is_ready());
        write_lines("new", SD_SYNC_LINES, 0);

        const char *log = read_log();
        CHECK(count_str(log, "kept\r\n") == (int)SD_SYNC_LINES);
        CHECK(count_str(log, "new\r\n") == (int)SD_SYNC_LINES);
        CHECK(count_str(log, HEADER) == 1);
    }
}

/* FAT가 아닌 카드(exFAT, 미포맷)는 COMM 에러 */
static void test_not_fat(void)
{
    reset_all();
    memset(disk[0], 0, SD_BLOCK_SIZE);
    CHECK(sd_logger_init(HEADER, 0) == APP_ERR_COMM);
    CHECK(!sd_logger_is_ready());
}

/* tick 오버플로 경계에서도 재시도 주기 유지 */
static void test_retry_tick_overflow(void)
{
    const uint32_t start = UINT32_MAX - 100U;
    reset_all();
    card_present = false;
    (void)sd_logger_init(HEADER, start);
    int before = init_calls;
    sd_logger_update(start + SD_RETRY_PERIOD_MS - 1U);
    CHECK(init_calls == before);
    sd_logger_update(start + SD_RETRY_PERIOD_MS);
    CHECK(init_calls == before + 1);
}

int main(void)
{
    MX_FATFS_Init();   /* 펌웨어 main()과 같은 순서 */

    test_header_and_sync();
    test_append_after_reboot();
    test_boot_without_card();
    test_remove_and_reinsert();
    test_write_fail_at_any_point();
    test_not_fat();
    test_retry_tick_overflow();

    printf("test_sd_logger: %d checks, %d failures\n", checks, failures);
    return (failures == 0) ? 0 : 1;
}
