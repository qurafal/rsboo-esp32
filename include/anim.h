#pragma once

#include <Arduino.h>
#include <Adafruit_GFX.h>
#include "RobotState.h"

namespace EyeAnim {
    // Merender satu frame ekspresi mata ke OLED kiri dan OLED kanan
    void renderEyes(
        Adafruit_GFX& leftOled,
        Adafruit_GFX& rightOled,
        RobotState state,
        uint32_t stateElapsedMs,
        uint16_t fgColor = 1,
        uint16_t bgColor = 0
    );
}