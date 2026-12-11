
#include <Arduino.h>
#include <WiFi.h>
#include <WiFiManager.h>
#include <WiFiUdp.h>
#include <esp_heap_caps.h>

#include "AudioManager.h"
#include "SpeechClient.h"
#include "LedManager.h"
#include "SpeakerManager.h"
#include "OledManager.h"
#include "RobotState.h"

// =============================================
// NETWORK CONFIGURATION (no hardcoded credentials / server endpoint)
// =============================================

static const char* AP_NAME = "RSBOO-Setup";
static const uint16_t UDP_DISCOVERY_PORT = 4210;
static const unsigned long BEACON_TIMEOUT_MS = 15000;
static const int RESET_PIN = 0; // GPIO 0 = BOOT button, active LOW
static const unsigned long RESET_HOLD_MS = 3000;

// =============================================
// OBJECTS & DISCOVERY STATE
// =============================================

AudioManager audioManager;
SpeechClient speechClient;
LedManager ledManager;
SpeakerManager speakerManager;
OledManager oledManager;

WiFiManager wm;
WiFiUDP udp;

IPAddress serverIP(0, 0, 0, 0);
uint16_t serverPort = 0;
bool serverDiscovered = false;
unsigned long lastBeaconMs = 0;
bool udpRunning = false;

unsigned long resetPressStartMs = 0;
bool resetTriggered = false;
bool bootComplete = false;
bool wasOnline = false;

// =============================================
// LONG-PRESS RESET (GPIO 0, >=3000 ms, post-boot only)
// =============================================

void serviceResetButton() {

    if (!bootComplete) return;

    if (digitalRead(RESET_PIN) == LOW) {

        if (resetPressStartMs == 0) resetPressStartMs = millis();

        if (!resetTriggered && millis() - resetPressStartMs >= RESET_HOLD_MS) {

            resetTriggered = true;

            udp.stop();
            udpRunning = false;
            serverDiscovered = false;

            wm.resetSettings();
            WiFi.disconnect(false, true);
            wm.startConfigPortal(AP_NAME);

            Serial.println("WiFi settings reset - config portal restarted");
        }

    } else {

        resetPressStartMs = 0;
        resetTriggered = false;
    }
}

// =============================================
// UDP SERVER BEACON DISCOVERY (port 4210)
// Frame: 0xAA 0x55 0x01 <port BE uint16>
// =============================================

void serviceUdpDiscovery() {

    if (WiFi.status() == WL_CONNECTED) {

        if (wm.getConfigPortalActive()) {
            wm.stopConfigPortal();
        }

        if (!udpRunning) {
            udp.begin(UDP_DISCOVERY_PORT);
            udpRunning = true;
            Serial.println("UDP discovery listening on 4210");
        }

        int packetSize = udp.parsePacket();

        if (packetSize > 0) {

            bool valid = false;

            if (packetSize == 5) {

                uint8_t buf[5];
                IPAddress remote = udp.remoteIP();

                if (udp.read(buf, 5) == 5 &&
                    buf[0] == 0xAA && buf[1] == 0x55 && buf[2] == 0x01) {

                    uint16_t port = (uint16_t)((buf[3] << 8) | buf[4]);

                    if (port != 0) {

                        bool changed = !serverDiscovered ||
                                       serverIP != remote ||
                                       serverPort != port;

                        serverIP = remote;
                        serverPort = port;
                        serverDiscovered = true;
                        lastBeaconMs = millis();
                        valid = true;

                        if (changed) {
                            Serial.printf("Server discovered: %s:%u\n",
                                          serverIP.toString().c_str(), serverPort);
                        }
                    }
                }
            }

            if (!valid) {
                udp.flush();
            }
        }

        if (serverDiscovered && millis() - lastBeaconMs > BEACON_TIMEOUT_MS) {
            serverDiscovered = false;
            Serial.println("Server beacon lost - discovery expired");
        }

    } else if (udpRunning) {

        udp.stop();
        udpRunning = false;
        serverDiscovered = false;

        Serial.println("Wi-Fi down - UDP listener stopped");
    }
}

// =============================================
// UNIFIED STATE HELPER
// =============================================

static void setSystemState(RobotState state) {
    ledManager.setState(state);
    oledManager.setState(state);
}

// Rewrite authority of a server-provided audio_url to the discovered endpoint.
String resolveAudioUrl(const String& raw) {

    String authority = serverIP.toString() + ":" + String(serverPort);

    int schemeEnd = raw.indexOf("://");

    if (schemeEnd >= 0) {

        int pathStart = raw.indexOf('/', schemeEnd + 3);

        if (pathStart >= 0) {
            return raw.substring(0, schemeEnd + 3) + authority + raw.substring(pathStart);
        }

        return raw.substring(0, schemeEnd + 3) + authority;
    }

    if (raw.startsWith("/")) {
        return "http://" + authority + raw;
    }

    return "http://" + authority + "/" + raw;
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

    ledManager.begin();
    ledManager.setState(RobotState::IDLE);

    if (!oledManager.begin()) {
        Serial.println("OLED initialization failed!");
    } else {
        oledManager.setState(RobotState::IDLE);
    }

    speakerManager.begin();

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

    // WiFiManager captive portal (non-blocking; serviced via wm.process()).
    // autoConnect() returns immediately: opens AP ESP32S3-Setup at
    // 192.168.4.1 when no valid NVS credentials exist, otherwise STA
    // connection proceeds asynchronously in process().
    WiFi.mode(WIFI_STA);
    WiFi.setSleep(false);

    wm.setConfigPortalBlocking(false);
    wm.setConfigPortalTimeout(0);
    wm.setBreakAfterConfig(false);
    wm.setSaveConfigCallback([]() {
        Serial.println("WiFi credentials saved");
    });

    speechClient.onServerReachable = []() {
        lastBeaconMs = millis();
    };

    wm.autoConnect(AP_NAME);

    // Initialize audio

    if (!initializeAudio()) {

        Serial.println("System halted!");

        while (true) {
            delay(1000);
        }
    }

    // GPIO 0 (BOOT) sampled only after boot completes, so strapping
    // and download-mode selection at power-on are unaffected.
    pinMode(RESET_PIN, INPUT_PULLUP);
    bootComplete = true;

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
    // 0. NON-BLOCKING NETWORK SERVICES
    // =========================================

    wm.process();
    serviceResetButton();
    serviceUdpDiscovery();

    // =========================================
    // 1. GATE AUDIO ON CONNECTION + DISCOVERY
    // Skip I2S reads while disconnected/undiscovered so wm.process()
    // runs at full speed during captive-portal setup.
    // =========================================

    bool online = (WiFi.status() == WL_CONNECTED && serverDiscovered);

    if (!online) {

        if (wasOnline) {
            audioManager.reset(); // discard stale recording on drop
            wasOnline = false;
        }

        setSystemState(RobotState::ERROR);
        ledManager.update();
        return;
    }

    wasOnline = true;

    // =========================================
    // 2. UPDATE LED (non-blocking, tanpa delay)
    // =========================================

    ledManager.update();

    // =========================================
    // 2b. AUTO-TRANSITION: REPLY_NO_AUDIO -> IDLE after ~1500ms
    // =========================================

    if (oledManager.getState() == RobotState::REPLY_NO_AUDIO) {
        // The OledManager tracks stateEnterMs internally.
        // We check elapsed time by comparing with a local timestamp.
        // Since we can't directly access OledManager's stateEnterMs,
        // we track it here using a static variable.
        static uint32_t replyNoAudioEnterMs = 0;
        static RobotState prevOledState = RobotState::IDLE;

        RobotState currOledState = oledManager.getState();
        if (prevOledState != currOledState) {
            if (currOledState == RobotState::REPLY_NO_AUDIO) {
                replyNoAudioEnterMs = millis();
            }
            prevOledState = currOledState;
        }

        if (currOledState == RobotState::REPLY_NO_AUDIO &&
            millis() - replyNoAudioEnterMs >= 1500) {
            setSystemState(RobotState::IDLE);
        }
    }

    // =========================================
    // 3. PROCESS AUDIO
    // =========================================

    if (!audioManager.isReady()) {
        audioManager.process();
    }

    // =========================================
    // 4. CHECK RECORDING STATUS
    // =========================================

    if (audioManager.isRecording()) {
        // Audio sedang direkam.
        setSystemState(RobotState::RECORDING);
        return;
    }

    // =========================================
    // 5. CHECK AUDIO READY
    // =========================================

    if (!audioManager.isReady()) {

        // Rekaman dibatalkan (mis. "Speech too short") atau belum ada
        // rekaman yang siap. Kembalikan LED ke IDLE (biru statis).
        if (!audioManager.isRecording()) {
            setSystemState(RobotState::IDLE);
        }
        return;
    }

    // =========================================
    // 6. SEND AUDIO TO SERVER (gated)
    // =========================================

    if (!(WiFi.status() == WL_CONNECTED && serverDiscovered)) {

        setSystemState(RobotState::ERROR);
        audioManager.reset();
        return;
    }

    speechClient.setServer(serverIP, serverPort, serverDiscovered);

    setSystemState(RobotState::PROCESSING);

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

    String text;
    String reply;
    bool hasAudio = false;
    String audioUrl;
    SpeechClient::SendResult result = speechClient.send(
        audioManager.getWavData(),
        audioManager.getWavSize(),
        text,
        reply,
        hasAudio,
        audioUrl
    );

    // =========================================
    // 7. HANDLE RESPONSE
    // =========================================

    switch (result) {
        case SpeechClient::SendResult::SuccessReply:
            Serial.println();
            Serial.println("==========================");
            Serial.println(" SPEECH RECOGNITION");
            Serial.println("==========================");

            Serial.println(text);

            if (reply.length() > 0) {
                Serial.print("Reply: ");
                Serial.println(reply);
            }

            Serial.println("==========================");

            if (hasAudio && audioUrl.length() > 0) {

                // Server mengirimkan audio balasan: nyalakan speaker,
                // jeda mikrofon selama pemutaran untuk mencegah echo loop.
                setSystemState(RobotState::PLAYING);

                String resolvedUrl = resolveAudioUrl(audioUrl);

                Serial.println();
                Serial.println("Memutar audio balasan dari server...");
                Serial.printf("URL: %s\n", resolvedUrl.c_str());

                bool played = speakerManager.playFromUrl(
                    resolvedUrl.c_str(),
                    speechClient.deviceToken
                );

                // Live HTTP response proves server reachability (revision 2).
                if (played) {
                    lastBeaconMs = millis();
                }

                Serial.println("Selesai memutar audio balasan.");

                // Setelah selesai memutar, kembali ke IDLE.
                setSystemState(RobotState::IDLE);

                // Baru reset mikrofon setelah speaker selesai,
                // agar suara speaker tidak ditangkap mikrofon (anti echo).
                audioManager.reset();

            } else {

                // Tidak ada audio balasan: REPLY_NO_AUDIO -> auto-transisi ke IDLE setelah ~1.5s
                setSystemState(RobotState::REPLY_NO_AUDIO);
            }
            break;

        case SpeechClient::SendResult::Ignored:
            Serial.println();
            Serial.println("Server mengabaikan (noise/bukan perintah).");
            setSystemState(RobotState::IDLE);
            break;

        case SpeechClient::SendResult::Error:
        default:
            Serial.println();
            Serial.println("Transcription failed or HTTP error!");
            setSystemState(RobotState::ERROR);
            break;
    }

    // =========================================
    // 8. RESET AUDIO BUFFER
    // =========================================

    Serial.println();
    Serial.println("Discarding previous recording...");

    audioManager.reset();

    Serial.println();
    Serial.println("================================");
    Serial.println(" LISTENING AGAIN");
    Serial.println("================================");

    Serial.println("Listening for new voice...");
}
