#include "OledManager.h"
#include "anim.h"

OledManager::OledManager()
    : oledLeft(nullptr),
      oledRight(nullptr),
      currentState(RobotState::IDLE),
      lastState(RobotState::IDLE),
      stateEnterMs(0),
      taskHandle(nullptr),
      stateMutex(nullptr),
      initialized(false) {}

OledManager::~OledManager() {
    if (taskHandle != nullptr) {
        vTaskDelete(taskHandle);
        taskHandle = nullptr;
    }
    if (stateMutex != nullptr) {
        vSemaphoreDelete(stateMutex);
        stateMutex = nullptr;
    }
    if (oledLeft != nullptr) {
        delete oledLeft;
        oledLeft = nullptr;
    }
    if (oledRight != nullptr) {
        delete oledRight;
        oledRight = nullptr;
    }
}

bool OledManager::begin() {
    if (initialized) return true;

    // Use global Wire (I2C0) and Wire1 (I2C1) like the working example
    Wire.begin(OLED_LEFT_SDA, OLED_LEFT_SCL, OLED_I2C_FREQ);
    Wire1.begin(OLED_RIGHT_SDA, OLED_RIGHT_SCL, OLED_I2C_FREQ);

    // Small delay for I2C bus stabilization
    vTaskDelay(pdMS_TO_TICKS(20));

    // Try both common SH1106 addresses: 0x3C and 0x3D
    uint8_t addrLeft = OLED_I2C_ADDR;
    uint8_t addrRight = OLED_I2C_ADDR;

    oledLeft = new Adafruit_SH1106G(OLED_WIDTH, OLED_HEIGHT, &Wire, -1);
    oledRight = new Adafruit_SH1106G(OLED_WIDTH, OLED_HEIGHT, &Wire1, -1);

    if (oledLeft == nullptr || oledRight == nullptr) {
        Serial.println("Failed to allocate SH1106G objects");
        return false;
    }

    // Left OLED (required)
    if (!oledLeft->begin(addrLeft, true)) {
        Serial.printf("Left OLED init failed at 0x%02X, trying 0x3D...\n", addrLeft);
        addrLeft = 0x3D;
        if (!oledLeft->begin(addrLeft, true)) {
            Serial.println("Left OLED (SH1106) init failed at both addresses");
            return false;
        }
    }

    // Right OLED (optional - don't fail if missing)
    bool rightOledOk = true;
    if (!oledRight->begin(addrRight, true)) {
        Serial.printf("Right OLED init failed at 0x%02X, trying 0x3D...\n", addrRight);
        addrRight = 0x3D;
        if (!oledRight->begin(addrRight, true)) {
            Serial.println("Right OLED not found (optional), continuing with left only");
            delete oledRight;
            oledRight = nullptr;
            rightOledOk = false;
        }
    }

    // Some SH1106 modules need column offset (132 cols, 128 visible)
    // oledLeft->setColumnOffset(2);  // Uncomment if needed
    // if (rightOledOk) oledRight->setColumnOffset(2);

    oledLeft->clearDisplay();
    oledLeft->display();
    if (rightOledOk) {
        oledRight->clearDisplay();
        oledRight->display();
    }

    stateMutex = xSemaphoreCreateMutex();
    if (stateMutex == nullptr) {
        Serial.println("Failed to create state mutex");
        return false;
    }

    // Increased stack to 8KB for GFX + trig math safety
    BaseType_t result = xTaskCreatePinnedToCore(
        taskWrapper,
        "OledTask",
        8192,
        this,
        1,
        &taskHandle,
        0
    );

    if (result != pdPASS) {
        Serial.println("Failed to create OLED FreeRTOS task");
        return false;
    }

    initialized = true;
    stateEnterMs = millis();
    Serial.println("OledManager initialized (dual SH1106 @ 100kHz, Core 0)");
    return true;
}

void OledManager::setState(RobotState newState) {
    if (stateMutex == nullptr) return;

    if (xSemaphoreTake(stateMutex, pdMS_TO_TICKS(10)) == pdTRUE) {
        if (currentState != newState) {
            currentState = newState;
            stateEnterMs = millis();
        }
        xSemaphoreGive(stateMutex);
    }
}

RobotState OledManager::getState() const {
    return currentState;
}

void OledManager::update() {
    // This is intentionally left empty for the main loop.
    // Actual rendering happens in the FreeRTOS task on Core 0.
    // This method exists for API consistency with LedManager.
}

void OledManager::taskWrapper(void* pvParameters) {
    OledManager* self = static_cast<OledManager*>(pvParameters);
    self->taskLoop();
}

void OledManager::taskLoop() {
    constexpr TickType_t frameDelay = pdMS_TO_TICKS(50);

    while (true) {
        RobotState state;
        uint32_t elapsedMs;

        if (stateMutex != nullptr && xSemaphoreTake(stateMutex, pdMS_TO_TICKS(5)) == pdTRUE) {
            state = currentState;
            elapsedMs = millis() - stateEnterMs;
            xSemaphoreGive(stateMutex);
        } else {
            state = currentState;
            elapsedMs = millis() - stateEnterMs;
        }

        if (oledLeft != nullptr) {
            Adafruit_GFX& rightDisplay = (oledRight != nullptr) ? *oledRight : *oledLeft;
            EyeAnim::renderEyes(*oledLeft, rightDisplay, state, elapsedMs, SH110X_WHITE, SH110X_BLACK);
            oledLeft->display();
            if (oledRight != nullptr) {
                oledRight->display();
            }
        }

        vTaskDelay(frameDelay);
    }
}
