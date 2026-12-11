#pragma once

#include <Arduino.h>

enum class RobotState : uint8_t {
    IDLE,
    RECORDING,
    PROCESSING,
    PLAYING,
    REPLY_NO_AUDIO,
    ERROR
};
