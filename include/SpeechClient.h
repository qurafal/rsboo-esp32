
#ifndef SPEECH_CLIENT_H
#define SPEECH_CLIENT_H

#include <Arduino.h>
#include <WiFi.h>
#include <HTTPClient.h>
#include <ArduinoJson.h>
#include <functional>

class SpeechClient {

public:

    // Hasil pengiriman ke server agar pemanggil bisa membedakan
    // 3 kasus: reply valid, diabaikan (noise), atau gagal/error.
    enum class SendResult {
        SuccessReply, // "success": true dan "ignored" false/tidak ada -> STATE_REPLY_BLINK
        Ignored,      // "ignored": true -> kembali STATE_IDLE tanpa berkedip
        Error         // Wi-Fi putus / HTTP error / JSON gagal -> STATE_ERROR
    };

    // Server endpoint supplied at runtime from UDP beacon discovery
    // (serverIP/serverPort/serverDiscovered in main.cpp). No hardcoded IP/port.
    IPAddress serverIP_ = IPAddress(0, 0, 0, 0);
    uint16_t serverPort_ = 0;
    bool serverDiscovered_ = false;

    // Invoked after any successful HTTP response so main.cpp can refresh
    // lastBeaconMs (a live response proves the server is still reachable).
    std::function<void()> onServerReachable = nullptr;

    void setServer(IPAddress ip, uint16_t port, bool discovered) {
        serverIP_ = ip;
        serverPort_ = port;
        serverDiscovered_ = discovered;
    }

    bool hasServer() const {
        return serverDiscovered_ && serverPort_ != 0 && serverIP_ != IPAddress(0, 0, 0, 0);
    }

    const char* deviceToken =
        "esp32-local-token";

    SendResult send(
        uint8_t* audio,
        size_t audioSize,
        String& outText,
        String& outReply,
        bool& outHasAudio,
        String& outAudioUrl
    ) {

        outText = "";
        outReply = "";
        outHasAudio = false;
        outAudioUrl = "";

        if (WiFi.status() != WL_CONNECTED) {
            Serial.println("WiFi not connected!");
            return SendResult::Error;
        }

        if (!hasServer()) {
            Serial.println("Server not discovered!");
            return SendResult::Error;
        }

        String serverURL = "http://" + serverIP_.toString() + ":" +
                           String(serverPort_) + "/transcribe";

        if (audio == nullptr || audioSize == 0) {
            Serial.println("Invalid audio data!");
            return SendResult::Error;
        }

        Serial.println();
        Serial.println("Uploading audio...");
        Serial.printf("Audio size: %u bytes\n",
                      (unsigned int)audioSize);

        WiFiClient client;
        HTTPClient http;

        // Timeout koneksi dan respons server
        
        http.setConnectTimeout(10000);
        http.setTimeout(90000);

        if (!http.begin(client, serverURL)) {
            Serial.println("HTTP begin failed!");
            return SendResult::Error;
        }

        http.addHeader("Content-Type", "audio/wav");
        http.addHeader("X-Device-Token", deviceToken);

        Serial.print("Server: ");
        Serial.println(serverURL);

        int statusCode = http.POST(audio, audioSize);

        if (statusCode > 0) {

            Serial.printf("HTTP Status: %d\n", statusCode);

            String response = http.getString();

            Serial.println("Server response:");
            Serial.println(response);

            if (statusCode == HTTP_CODE_OK) {

                if (onServerReachable) onServerReachable();

                JsonDocument doc;

                DeserializationError error =
                    deserializeJson(doc, response);

                if (!error) {

                    bool serverSuccess =
                        doc["success"] | false;

                    bool ignored =
                        doc["ignored"] | false;

                    const char* transcript =
                        doc["text"] | "";

                    const char* serverReply =
                        doc["reply"] | "";

                    bool hasAudio =
                        doc["has_audio"] | false;

                    const char* audioUrl =
                        doc["audio_url"] | "";

                    outText = transcript;
                    outReply = serverReply;
                    outHasAudio = hasAudio;
                    outAudioUrl = audioUrl;

                    // Server mengabaikan karena noise -> tidak berkedip.
                    if (ignored) {
                        Serial.println();
                        Serial.println("Server mengabaikan (noise/bukan perintah).");
                        http.end();
                        return SendResult::Ignored;
                    }

                    // Reply valid.
                    if (serverSuccess && strlen(transcript) > 0) {

                        Serial.println();
                        Serial.println("==========================");
                        Serial.println(" SPEECH RECOGNITION");
                        Serial.println("==========================");

                        Serial.println(transcript);

                        if (strlen(serverReply) > 0) {
                            Serial.print("Reply: ");
                            Serial.println(serverReply);
                        }

                        Serial.println("==========================");

                        http.end();
                        return SendResult::SuccessReply;
                    }
                    else {
                        Serial.println("Transcription returned empty text or failed!");
                    }

                }
                else {
                    Serial.print("JSON parsing failed: ");
                    Serial.println(error.c_str());
                }

            }
            else {
                Serial.println("Server returned an HTTP error!");
            }

        }
        else {

            Serial.print("HTTP Error: ");
            Serial.println(http.errorToString(statusCode));

        }

        http.end();

        return SendResult::Error;
    }
};

#endif
