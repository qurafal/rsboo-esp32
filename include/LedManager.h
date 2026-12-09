
#ifndef LED_MANAGER_H
#define LED_MANAGER_H

#include <Arduino.h>

// GPIO NeoPixel (WS2812) onboard ESP32-S3.
// ESP32-S3-DevKitC-1: GPIO 48 (board lain/varian: GPIO 38).
#ifndef LED_PIN
#define LED_PIN 48
#endif

class LedManager {

public:

    enum State {
        STATE_IDLE,
        STATE_LISTENING,
        STATE_PROCESSING,
        STATE_REPLY_BLINK,
        STATE_SPEAKING,
        STATE_ERROR
    };

    LedManager()
        : state(STATE_IDLE),
          pin(LED_PIN),
          lastBlink(0),
          blinkCount(0),
          ledOn(false),
          lastApplied(STATE_IDLE) {}

    void begin() {
        state = STATE_IDLE;
        blinkCount = 0;
        ledOn = false;
        lastBlink = 0;
        lastApplied = STATE_IDLE;
        applyState();
    }

    State currentState() const { return state; }

    void setState(State s) {
        // STATE_IDLE tidak boleh menimpa STATE_REPLY_BLINK sebelum
        // 3 kali kedipan selesai.
        if (s == STATE_IDLE && state == STATE_REPLY_BLINK && blinkCount < 3) {
            return;
        }
        if (state != s) {
            state = s;
            if (s == STATE_REPLY_BLINK) {
                blinkCount = 0;
                ledOn = false;
                lastBlink = 0;
            }
            applyState();
        }
    }

    // Non-blocking: panggil terus-menerus di loop(). DILARANG pakai delay()
    // di sini agar pembacaan mikrofon I2S tidak terganggu.
    void update() {
        unsigned long now = millis();

        if (state == STATE_REPLY_BLINK) {
            if (now - lastBlink >= BLINK_INTERVAL) {
                lastBlink = now;
                ledOn = !ledOn;

                if (ledOn) {
                    neopixelWrite(pin, 0, 0, 255); // biru
                    blinkCount++;
                } else {
                    neopixelWrite(pin, 0, 0, 0);
                }

                if (blinkCount >= 3) {
                    state = STATE_IDLE;
                    ledOn = false;
                    neopixelWrite(pin, 0, 0, 255); // biru statis setelah selesai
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

    static constexpr unsigned long BLINK_INTERVAL = 150; // ms

    State state;
    const int pin;
    unsigned long lastBlink;
    int blinkCount;
    bool ledOn;
    State lastApplied;

    void applyState() {
        switch (state) {
            case STATE_IDLE:
                neopixelWrite(pin, 0, 0, 255); // biru statis
                break;
            case STATE_LISTENING:
                neopixelWrite(pin, 0, 255, 0); // hijau statis
                break;
            case STATE_PROCESSING:
                neopixelWrite(pin, 255, 255, 0); // kuning statis
                break;
            case STATE_SPEAKING:
                neopixelWrite(pin, 60, 0, 60); // ungu/magenta statis
                break;
            case STATE_ERROR:
                neopixelWrite(pin, 255, 0, 0); // merah statis
                break;
            case STATE_REPLY_BLINK:
                // Diangani langsung di update() (non-blocking blink).
                break;
        }
    }
};

#endif
