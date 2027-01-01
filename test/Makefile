# 호스트(PC) 단위 테스트. CubeIDE 빌드에는 포함되지 않음 (.cproject 소스 경로에 test/ 없음)
# 실행: make -C test

CC      ?= cc
CFLAGS  := -std=c11 -Wall -Wextra -Werror -g -I../Core/Inc
BUILD   := build

# SD 로거 테스트: FatFs는 실제 코드를 쓰고 HAL 헤더만 stubs/로 대체 (stubs가 Core/Inc보다 먼저 와야 함)
FATFS_SRC := ../Middlewares/Third_Party/FatFs/src
SD_CFLAGS := -std=c11 -g -Istubs -I../Core/Inc -I../FATFS/App -I../FATFS/Target -I$(FATFS_SRC) -include stubs/integer_host.h
SD_OWN    := test_sd_logger.c ../Core/Src/sd_logger.c ../FATFS/Target/user_diskio.c
SD_VENDOR := ../FATFS/App/fatfs.c $(FATFS_SRC)/ff.c $(FATFS_SRC)/diskio.c $(FATFS_SRC)/ff_gen_drv.c

.PHONY: all clean

all: $(BUILD)/test_watering $(BUILD)/test_lighting $(BUILD)/test_sd_logger $(BUILD)/test_light_sensor
	./$(BUILD)/test_watering
	./$(BUILD)/test_lighting
	./$(BUILD)/test_sd_logger
	./$(BUILD)/test_light_sensor

$(BUILD)/test_watering: test_watering.c ../Core/Src/watering.c ../Core/Inc/watering.h ../Core/Inc/pump.h ../Core/Inc/config.h | $(BUILD)
	$(CC) $(CFLAGS) -o $@ test_watering.c ../Core/Src/watering.c

$(BUILD)/test_lighting: test_lighting.c ../Core/Src/lighting.c ../Core/Inc/lighting.h ../Core/Inc/led.h ../Core/Inc/config.h | $(BUILD)
	$(CC) $(CFLAGS) -o $@ test_lighting.c ../Core/Src/lighting.c

# 직접 작성한 코드만 경고를 에러로 처리하고, FatFs(외부 코드)는 경고를 끈다
$(BUILD)/test_sd_logger: $(SD_OWN) $(SD_VENDOR) $(wildcard stubs/*.h) ../Core/Inc/sd_logger.h ../Core/Inc/sd_spi.h ../Core/Inc/config.h ../FATFS/Target/ffconf.h | $(BUILD)
	$(CC) $(SD_CFLAGS) -w -r -o $(BUILD)/fatfs_host.o $(SD_VENDOR)
	$(CC) $(SD_CFLAGS) -Wall -Wextra -Werror -o $@ $(SD_OWN) $(BUILD)/fatfs_host.o

# HAL 헤더(i2c.h)만 stubs_light/의 가짜로 대체 (Core/Inc보다 먼저 와야 함)
$(BUILD)/test_light_sensor: test_light_sensor.c stubs_light/i2c.h ../Core/Src/light_sensor.c ../Core/Inc/light_sensor.h ../Core/Inc/config.h | $(BUILD)
	$(CC) -Istubs_light $(CFLAGS) -o $@ test_light_sensor.c ../Core/Src/light_sensor.c

$(BUILD):
	mkdir -p $(BUILD)

clean:
	rm -rf $(BUILD)
