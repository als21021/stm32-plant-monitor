# 호스트(PC) 단위 테스트. CubeIDE 빌드에는 포함되지 않음 (.cproject 소스 경로는 Core, Drivers만)
# 실행: make -C test

CC      ?= cc
CFLAGS  := -std=c11 -Wall -Wextra -Werror -g -I../Core/Inc
BUILD   := build

.PHONY: all clean

all: $(BUILD)/test_watering $(BUILD)/test_lighting $(BUILD)/test_light_sensor
	./$(BUILD)/test_watering
	./$(BUILD)/test_lighting
	./$(BUILD)/test_light_sensor

$(BUILD)/test_watering: test_watering.c ../Core/Src/watering.c ../Core/Inc/watering.h ../Core/Inc/pump.h ../Core/Inc/config.h | $(BUILD)
	$(CC) $(CFLAGS) -o $@ test_watering.c ../Core/Src/watering.c

$(BUILD)/test_lighting: test_lighting.c ../Core/Src/lighting.c ../Core/Inc/lighting.h ../Core/Inc/led.h ../Core/Inc/config.h | $(BUILD)
	$(CC) $(CFLAGS) -o $@ test_lighting.c ../Core/Src/lighting.c

# HAL 헤더(i2c.h)만 stubs_light/의 가짜로 대체 (Core/Inc보다 먼저 와야 함)
$(BUILD)/test_light_sensor: test_light_sensor.c stubs_light/i2c.h ../Core/Src/light_sensor.c ../Core/Inc/light_sensor.h ../Core/Inc/config.h | $(BUILD)
	$(CC) -Istubs_light $(CFLAGS) -o $@ test_light_sensor.c ../Core/Src/light_sensor.c

$(BUILD):
	mkdir -p $(BUILD)

clean:
	rm -rf $(BUILD)
