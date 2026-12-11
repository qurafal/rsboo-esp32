#ifndef LED_MANAGER_H
#define LED_MANAGER_H

#include <Arduino.h>
#include "RobotState.h"

#ifndef LED_PIN
#define LED_PIN 48
#endif

class LedManager {

public:

    LedManager()
        : state(RobotState::IDLE),
          pin(LED_PIN),
          lastBlink(0),
          blinkCount(0),
          ledOn(false),
          lastApplied(RobotState::IDLE) {}

    void begin() {
        state = RobotState::IDLE;
        blinkCount = 0;
        ledOn = false;
        lastBlink = 0;
        lastApplied = RobotState::IDLE;
        applyState();
    }

    RobotState currentState() const { return state; }

    void setState(RobotState s) {
        if (s == RobotState::IDLE && state == RobotState::REPLY_NO_AUDIO && blinkCount < 3) {
            return;
        }
        if (state != s) {
            state = s;
            if (s == RobotState::REPLY_NO_AUDIO) {
                blinkCount = 0;
                ledOn = false;
                lastBlink = 0;
            }
            applyState();
        }
    }

    void update() {
        unsigned long now = millis();

        if (state == RobotState::REPLY_NO_AUDIO) {
            if (now - lastBlink >= BLINK_INTERVAL) {
                lastBlink = now;
                ledOn = !ledOn;

                if (ledOn) {
                    neopixelWrite(pin, 0, 0, 255);
                    blinkCount++;
                } else {
                    neopixelWrite(pin, 0, 0, 0);
                }

                if (blinkCount >= 3) {
                    state = RobotState::IDLE;
                    ledOn = false;
                    neopixelWrite(pin, 0, 0, 255);
                }
            }
            return;
        }

        if (lastApplied != state) {
            lastApplied = state;
            applyState();
        }
    }

private:

    static constexpr unsigned long BLINK_INTERVAL = 150;

    RobotState state;
    const int pin;
    unsigned long lastBlink;
    int blinkCount;
    bool ledOn;
    RobotState lastApplied;

    void applyState() {
        switch (state) {
            case RobotState::IDLE:
                neopixelWrite(pin, 0, 0, 255);
                break;
            case RobotState::RECORDING:
                neopixelWrite(pin, 0, 255, 0);
                break;
            case RobotState::PROCESSING:
                neopixelWrite(pin, 255, 255, 0);
                break;
            case RobotState::PLAYING:
                neopixelWrite(pin, 60, 0, 60);
                break;
            case RobotState::ERROR:
                neopixelWrite(pin, 255, 0, 0);
                break;
            case RobotState::REPLY_NO_AUDIO:
                break;
        }
    }
};

#endif
