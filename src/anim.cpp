#include "anim.h"
#include <math.h>

namespace {
    constexpr int SCREEN_W = 128;
    constexpr int SCREEN_H = 64;
    constexpr int CX = SCREEN_W / 2; // 64
    constexpr int CY = SCREEN_H / 2; // 32

    // Helper: Menggambar garis tebal dengan ujung membulat
    void drawThickLine(Adafruit_GFX& gfx, float x0, float y0, float x1, float y1, int thickness, uint16_t color) {
        float dx = x1 - x0;
        float dy = y1 - y0;
        float len = hypotf(dx, dy);
        int radius = thickness / 2;

        if (len < 0.5f) {
            gfx.fillCircle((int)roundf(x0), (int)roundf(y0), radius, color);
            return;
        }

        float halfW = thickness * 0.5f;
        float px = (-dy / len) * halfW;
        float py = (dx / len) * halfW;

        int ax = (int)roundf(x0 + px);
        int ay = (int)roundf(y0 + py);
        int bx = (int)roundf(x0 - px);
        int by = (int)roundf(y0 - py);
        int cx = (int)roundf(x1 - px);
        int cy = (int)roundf(y1 - py);
        int dxPt = (int)roundf(x1 + px);
        int dyPt = (int)roundf(y1 + py);

        gfx.fillTriangle(ax, ay, bx, by, cx, cy, color);
        gfx.fillTriangle(ax, ay, cx, cy, dxPt, dyPt, color);
        gfx.fillCircle((int)roundf(x0), (int)roundf(y0), radius, color);
        gfx.fillCircle((int)roundf(x1), (int)roundf(y1), radius, color);
    }

    // Helper: Cincin tebal solid
    void drawRing(Adafruit_GFX& gfx, int cx, int cy, int rOuter, int rInner, uint16_t fg, uint16_t bg) {
        if (rOuter > 0) gfx.fillCircle(cx, cy, rOuter, fg);
        if (rInner > 0) gfx.fillCircle(cx, cy, rInner, bg);
    }

    // Animasi 1 (RECORDING): Cincin ganda konsentris asimetris (kiri besar, kanan kecil) + denyut halus
    void drawAnim1Concentric(Adafruit_GFX& gfx, bool isLeftEye, uint32_t elapsedMs, uint16_t fg, uint16_t bg) {
        float pulse = sinf(elapsedMs * 0.0065f) * 1.8f;
        int delta = (int)roundf(pulse);

        if (isLeftEye) {
            // Mata kiri lebih besar sesuai gambar #1
            drawRing(gfx, CX, CY, 26 + delta, 20 + delta, fg, bg);
            drawRing(gfx, CX, CY, 13 + delta, 8 + delta, fg, bg);
        } else {
            // Mata kanan lebih kecil sesuai gambar #1
            drawRing(gfx, CX, CY, 18 + delta, 13 + delta, fg, bg);
            drawRing(gfx, CX, CY, 8 + delta, 4 + delta, fg, bg);
        }
    }

    // Animasi 2 (PROCESSING): Spiral tebal berputar
    void drawAnim2Spiral(Adafruit_GFX& gfx, uint32_t elapsedMs, uint16_t fg) {
        constexpr float MAX_THETA = 4.3f * PI; // ~2.15 putaran spiral sesuai gambar #2
        constexpr float STEP_THETA = 0.16f;
        constexpr float MAX_RADIUS = 25.0f;
        constexpr int STROKE = 4;

        float rotation = elapsedMs * 0.007f; // Kecepatan putar

        float prevX = CX;
        float prevY = CY;
        bool hasPrev = false;

        for (float theta = 0.0f; theta <= MAX_THETA; theta += STEP_THETA) {
            float r = 1.5f + (theta / MAX_THETA) * MAX_RADIUS;
            float angle = theta + rotation;
            float x = CX + cosf(angle) * r;
            float y = CY + sinf(angle) * r;

            if (hasPrev) {
                drawThickLine(gfx, prevX, prevY, x, y, STROKE, fg);
            }
            prevX = x;
            prevY = y;
            hasPrev = true;
        }
    }

    // Animasi 3 (IDLE & transisi): Cincin tebal dengan dukungan efek kedip vertikal
    void drawAnim3RingBlink(Adafruit_GFX& gfx, float openRatio, uint16_t fg, uint16_t bg) {
        constexpr int R_OUT = 24;
        constexpr int R_IN = 17;

        if (openRatio >= 0.96f) {
            drawRing(gfx, CX, CY, R_OUT, R_IN, fg, bg);
            return;
        }

        if (openRatio <= 0.16f) {
            // Mata terpejam menjadi garis horizontal membulat
            gfx.fillRoundRect(CX - R_OUT, CY - 2, R_OUT * 2, 5, 2, fg);
            return;
        }

        // Interpolasi vertikal saat proses menutup/membuka kelopak
        float ryOut = R_OUT * openRatio;
        float ryIn = R_IN * openRatio;
        int yMax = (int)ceilf(ryOut);

        for (int dy = -yMax; dy <= yMax; dy++) {
            float normYOut = (float)dy / ryOut;
            if (fabsf(normYOut) > 1.0f) continue;

            int halfWOut = (int)roundf(R_OUT * sqrtf(1.0f - normYOut * normYOut));
            gfx.drawFastHLine(CX - halfWOut, CY + dy, halfWOut * 2 + 1, fg);

            float normYIn = (float)dy / ryIn;
            if (fabsf(normYIn) < 1.0f) {
                int halfWIn = (int)roundf(R_IN * sqrtf(1.0f - normYIn * normYIn));
                if (halfWIn > 0) {
                    gfx.drawFastHLine(CX - halfWIn, CY + dy, halfWIn * 2 + 1, bg);
                }
            }
        }
    }

    // Animasi 4 (PLAYING): Chevron '>' (kiri) dan '<' (kanan) sesuai gambar #4
    void drawAnim4Chevron(Adafruit_GFX& gfx, bool isLeftEye, uint16_t fg) {
        constexpr int STROKE = 7;
        if (isLeftEye) {
            // Bentuk '>'
            drawThickLine(gfx, 42, 13, 86, CY, STROKE, fg);
            drawThickLine(gfx, 86, CY, 42, 51, STROKE, fg);
        } else {
            // Bentuk '<'
            drawThickLine(gfx, 86, 13, 42, CY, STROKE, fg);
            drawThickLine(gfx, 42, CY, 86, 51, STROKE, fg);
        }
    }

    // Ekspresi 'X' (ERROR & Reply No Audio)
    void drawAnimX(Adafruit_GFX& gfx, uint16_t fg) {
        constexpr int STROKE = 7;
        drawThickLine(gfx, 42, 12, 86, 52, STROKE, fg);
        drawThickLine(gfx, 86, 12, 42, 52, STROKE, fg);
    }

    // Menghitung rasio buka-tutup mata untuk kedipan natural di state IDLE
    float computeIdleBlinkRatio(uint32_t elapsedMs) {
        constexpr uint32_t BLINK_PERIOD_MS = 3200;
        constexpr uint32_t CLOSE_DUR_MS = 110;
        constexpr uint32_t OPEN_DUR_MS = 130;
        constexpr uint32_t TOTAL_BLINK_MS = CLOSE_DUR_MS + OPEN_DUR_MS;

        uint32_t t = elapsedMs % BLINK_PERIOD_MS;
        if (t >= TOTAL_BLINK_MS) {
            return 1.0f;
        }
        if (t < CLOSE_DUR_MS) {
            return 1.0f - ((float)t / (float)CLOSE_DUR_MS);
        }
        return (float)(t - CLOSE_DUR_MS) / (float)OPEN_DUR_MS;
    }
}

namespace EyeAnim {
    void renderEyes(
        Adafruit_GFX& leftOled,
        Adafruit_GFX& rightOled,
        RobotState state,
        uint32_t stateElapsedMs,
        uint16_t fgColor,
        uint16_t bgColor
    ) {
        leftOled.fillScreen(bgColor);
        rightOled.fillScreen(bgColor);

        switch (state) {
            case RobotState::IDLE: {
                float openRatio = computeIdleBlinkRatio(stateElapsedMs);
                drawAnim3RingBlink(leftOled, openRatio, fgColor, bgColor);
                drawAnim3RingBlink(rightOled, openRatio, fgColor, bgColor);
                break;
            }

            case RobotState::RECORDING: {
                drawAnim1Concentric(leftOled, true, stateElapsedMs, fgColor, bgColor);
                drawAnim1Concentric(rightOled, false, stateElapsedMs, fgColor, bgColor);
                break;
            }

            case RobotState::PROCESSING: {
                drawAnim2Spiral(leftOled, stateElapsedMs, fgColor);
                drawAnim2Spiral(rightOled, stateElapsedMs, fgColor);
                break;
            }

            case RobotState::PLAYING: {
                // Urutan statis berulang: 4 ('>' '<') -> 3 ('O' 'O') -> 4 ('>' '<')
                uint32_t phase = stateElapsedMs % 1650;
                if (phase < 550) {
                    drawAnim4Chevron(leftOled, true, fgColor);
                    drawAnim4Chevron(rightOled, false, fgColor);
                } else if (phase < 1100) {
                    drawAnim3RingBlink(leftOled, 1.0f, fgColor, bgColor);
                    drawAnim3RingBlink(rightOled, 1.0f, fgColor, bgColor);
                } else {
                    drawAnim4Chevron(leftOled, true, fgColor);
                    drawAnim4Chevron(rightOled, false, fgColor);
                }
                break;
            }

            case RobotState::REPLY_NO_AUDIO: {
                // Urutan transien (~1.5 detik): 3 ('O' 'O') -> 'X' -> 3 ('O' 'O')
                if (stateElapsedMs < 400) {
                    drawAnim3RingBlink(leftOled, 1.0f, fgColor, bgColor);
                    drawAnim3RingBlink(rightOled, 1.0f, fgColor, bgColor);
                } else if (stateElapsedMs < 1100) {
                    drawAnimX(leftOled, fgColor);
                    drawAnimX(rightOled, fgColor);
                } else {
                    drawAnim3RingBlink(leftOled, 1.0f, fgColor, bgColor);
                    drawAnim3RingBlink(rightOled, 1.0f, fgColor, bgColor);
                }
                break;
            }

            case RobotState::ERROR:
            default: {
                drawAnimX(leftOled, fgColor);
                drawAnimX(rightOled, fgColor);
                break;
            }
        }
    }
}