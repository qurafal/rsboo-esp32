#pragma once

#include <Arduino.h>
#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SH110X.h>
#include "RobotState.h"

#ifndef OLED_LEFT_SDA
#define OLED_LEFT_SDA 9
#endif

#ifndef OLED_LEFT_SCL
#define OLED_LEFT_SCL 10
#endif

#ifndef OLED_RIGHT_SDA
#define OLED_RIGHT_SDA 11
#endif

#ifndef OLED_RIGHT_SCL
#define OLED_RIGHT_SCL 12
#endif

#ifndef OLED_I2C_ADDR
#define OLED_I2C_ADDR 0x3C
#endif

#ifndef OLED_I2C_FREQ
#define OLED_I2C_FREQ 400000
#endif

#ifndef OLED_WIDTH
#define OLED_WIDTH 128
#endif

#ifndef OLED_HEIGHT
#define OLED_HEIGHT 64
#endif

#if defined(I2S_BCLK) && (I2S_BCLK == OLED_LEFT_SDA || I2S_BCLK == OLED_LEFT_SCL || I2S_BCLK == OLED_RIGHT_SDA || I2S_BCLK == OLED_RIGHT_SCL)
#warning "OLED I2C pins may conflict with AudioManager I2S pins"
#endif

#if defined(I2S_SPEAKER_BCLK) && (I2S_SPEAKER_BCLK == OLED_LEFT_SDA || I2S_SPEAKER_BCLK == OLED_LEFT_SCL || I2S_SPEAKER_BCLK == OLED_RIGHT_SDA || I2S_SPEAKER_BCLK == OLED_RIGHT_SCL)
#warning "OLED I2C pins may conflict with SpeakerManager I2S pins"
#endif

class OledManager {
public:
    OledManager();
    ~OledManager();

    bool begin();
    void setState(RobotState newState);
    RobotState getState() const;

    void update();

private:
    static void taskWrapper(void* pvParameters);
    void taskLoop();

    TwoWire* wireLeft;
    TwoWire* wireRight;
    Adafruit_SH1106G* oledLeft;
    Adafruit_SH1106G* oledRight;

    RobotState currentState;
    RobotState lastState;
    uint32_t stateEnterMs;
    TaskHandle_t taskHandle;
    SemaphoreHandle_t stateMutex;
    bool initialized;
};
