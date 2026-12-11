#include "OledManager.h"
#include "anim.h"

OledManager::OledManager()
    : wireLeft(nullptr),
      wireRight(nullptr),
      oledLeft(nullptr),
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
    if (wireLeft != nullptr) {
        delete wireLeft;
        wireLeft = nullptr;
    }
    if (wireRight != nullptr) {
        delete wireRight;
        wireRight = nullptr;
    }
}

bool OledManager::begin() {
    if (initialized) return true;

    wireLeft = new TwoWire(0);
    wireRight = new TwoWire(1);

    if (wireLeft == nullptr || wireRight != nullptr) {
        Serial.println("Failed to allocate TwoWire objects");
        return false;
    }

    wireLeft->begin(OLED_LEFT_SDA, OLED_LEFT_SCL, OLED_I2C_FREQ);
    wireRight->begin(OLED_RIGHT_SDA, OLED_RIGHT_SCL, OLED_I2C_FREQ);

    oledLeft = new Adafruit_SH1106G(OLED_WIDTH, OLED_HEIGHT, wireLeft, -1);
    oledRight = new Adafruit_SH1106G(OLED_WIDTH, OLED_HEIGHT, wireRight, -1);

    if (oledLeft == nullptr || oledRight == nullptr) {
        Serial.println("Failed to allocate SH1106G objects");
        return false;
    }

    if (!oledLeft->begin(OLED_I2C_ADDR, true)) {
        Serial.println("Left OLED (SH1106) init failed");
        return false;
    }

    if (!oledRight->begin(OLED_I2C_ADDR, true)) {
        Serial.println("Right OLED (SH1106) init failed");
        return false;
    }

    oledLeft->clearDisplay();
    oledRight->clearDisplay();
    oledLeft->display();
    oledRight->display();

    stateMutex = xSemaphoreCreateMutex();
    if (stateMutex == nullptr) {
        Serial.println("Failed to create state mutex");
        return false;
    }

    BaseType_t result = xTaskCreatePinnedToCore(
        taskWrapper,
        "OledTask",
        4096,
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
    Serial.println("OledManager initialized (dual SH1106 @ 400kHz, Core 0)");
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

        if (oledLeft != nullptr && oledRight != nullptr) {
            EyeAnim::renderEyes(*oledLeft, *oledRight, state, elapsedMs, SH110X_WHITE, SH110X_BLACK);
            oledLeft->display();
            oledRight->display();
        }

        vTaskDelay(frameDelay);
    }
}
