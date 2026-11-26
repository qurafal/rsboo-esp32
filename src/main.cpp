
#include <Arduino.h>
#include <WiFi.h>
#include <esp_heap_caps.h>

#include "AudioManager.h"
#include "SpeechClient.h"

// =============================================
// WIFI CONFIGURATION
// =============================================

const char* WIFI_SSID = "LOCK_IN";
const char* WIFI_PASSWORD = "yasayasetuju";

const unsigned long WIFI_TIMEOUT = 20000;

// =============================================
// OBJECTS
// =============================================

AudioManager audioManager;
SpeechClient speechClient;

// =============================================
// CONNECT WIFI
// =============================================

bool connectWiFi() {

    Serial.println();
    Serial.println("================================");
    Serial.println(" CONNECTING TO WIFI");
    Serial.println("================================");

    WiFi.mode(WIFI_STA);
    WiFi.setSleep(false);

    WiFi.begin(WIFI_SSID, WIFI_PASSWORD);

    unsigned long startTime = millis();

    while (WiFi.status() != WL_CONNECTED) {

        delay(500);
        Serial.print(".");

        if (millis() - startTime >= WIFI_TIMEOUT) {

            Serial.println();
            Serial.println("WiFi connection timeout!");

            WiFi.disconnect();
            return false;
        }
    }

    Serial.println();
    Serial.println("WiFi Connected!");

    Serial.print("SSID: ");
    Serial.println(WiFi.SSID());

    Serial.print("IP Address: ");
    Serial.println(WiFi.localIP());

    Serial.print("Signal Strength: ");
    Serial.print(WiFi.RSSI());
    Serial.println(" dBm");

    Serial.println("================================");

    return true;
}

// =============================================
// INITIALIZE AUDIO
// =============================================

bool initializeAudio() {

    Serial.println();
    Serial.println("================================");
    Serial.println(" INITIALIZING AUDIO");
    Serial.println("================================");

    if (!audioManager.begin()) {

        Serial.println("Audio initialization failed!");
        return false;
    }

    Serial.println("INMP441 initialized!");

    return true;
}

// =============================================
// SETUP
// =============================================

void setup() {

    Serial.begin(115200);
    delay(1000);

    Serial.println();
    Serial.println("================================");
    Serial.println(" ESP32-S3 SPEECH RECOGNITION");
    Serial.println("================================");

    Serial.println("========== MEMORY INFO ==========");

    Serial.printf(
        "PSRAM Available: %s\n",
        psramFound() ? "YES" : "NO"
    );

    Serial.printf(
        "PSRAM Size: %u bytes\n",
        ESP.getPsramSize()
    );

    Serial.printf(
        "Free Heap: %u bytes\n",
        ESP.getFreeHeap()
    );

    Serial.printf(
        "Largest Free Block: %u bytes\n",
        heap_caps_get_largest_free_block(MALLOC_CAP_8BIT)
    );

    Serial.println("=================================");

    // Initialize audio

    if (!initializeAudio()) {

        Serial.println("System halted!");

        while (true) {
            delay(1000);
        }
    }

    // Connect WiFi

    if (!connectWiFi()) {

        Serial.println("WiFi unavailable.");
        Serial.println("System will retry in loop.");
    }

    // System ready

    Serial.println();
    Serial.println("================================");
    Serial.println(" SYSTEM READY");
    Serial.println("================================");

    Serial.println("Voice detection: ACTIVE");
    Serial.println("Recording mode: AUTOMATIC");
    Serial.println("Silence timeout: 1.5 seconds");

    Serial.println();
    Serial.println("Listening for voice...");
}

// =============================================
// LOOP
// =============================================

void loop() {

    // =========================================
    // 1. CHECK WIFI
    // =========================================

    if (WiFi.status() != WL_CONNECTED) {

        Serial.println();
        Serial.println("WiFi disconnected!");

        if (!connectWiFi()) {

            delay(3000);
            return;
        }

        Serial.println("WiFi reconnected!");

        // Buang buffer lama setelah koneksi pulih
        audioManager.reset();

        Serial.println("Listening for voice...");
    }

    // =========================================
    // 2. PROCESS AUDIO
    // =========================================

    if (!audioManager.isReady()) {
        audioManager.process();
    }

    // =========================================
    // 3. CHECK RECORDING STATUS
    // =========================================

    if (audioManager.isRecording()) {
        // Audio sedang direkam.
        return;
    }

    // =========================================
    // 4. CHECK AUDIO READY
    // =========================================

    if (!audioManager.isReady()) {
        return;
    }

    // =========================================
    // 5. SEND AUDIO TO SERVER
    // =========================================

    Serial.println();
    Serial.println("================================");
    Serial.println(" RECORDING FINISHED");
    Serial.println("================================");

    Serial.printf(
        "WAV Size: %u bytes\n",
        (unsigned int)audioManager.getWavSize()
    );

    Serial.println();
    Serial.println("Uploading audio to server...");

    bool uploadResult = speechClient.send(
        audioManager.getWavData(),
        audioManager.getWavSize()
    );

    // =========================================
    // 6. HANDLE RESPONSE
    // =========================================

    if (uploadResult) {

        Serial.println();
        Serial.println("Transcription completed!");

    } else {

        Serial.println();
        Serial.println("Transcription failed or empty!");

    }

    // =========================================
    // 7. RESET AUDIO BUFFER
    // =========================================

    Serial.println();
    Serial.println("Discarding previous recording...");

    audioManager.reset();

    Serial.println();
    Serial.println("================================");
    Serial.println(" LISTENING AGAIN");
    Serial.println("================================");

    Serial.println("Listening for new voice...");

    delay(100);
}
