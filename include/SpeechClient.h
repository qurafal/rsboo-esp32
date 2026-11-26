
#ifndef SPEECH_CLIENT_H
#define SPEECH_CLIENT_H

#include <Arduino.h>
#include <WiFi.h>
#include <HTTPClient.h>
#include <ArduinoJson.h>

class SpeechClient {

public:

    // GANTI IP INI DENGAN IPv4 LAPTOP KAMU
    const char* serverURL =
        "http://192.168.1.17:8000/transcribe";

    const char* deviceToken =
        "esp32-local-token";

    bool send(uint8_t* audio, size_t audioSize) {

        if (WiFi.status() != WL_CONNECTED) {
            Serial.println("WiFi not connected!");
            return false;
        }

        if (audio == nullptr || audioSize == 0) {
            Serial.println("Invalid audio data!");
            return false;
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
            return false;
        }

        http.addHeader("Content-Type", "audio/wav");
        http.addHeader("X-Device-Token", deviceToken);

        Serial.print("Server: ");
        Serial.println(serverURL);

        int statusCode = http.POST(audio, audioSize);

        bool success = false;

        if (statusCode > 0) {

            Serial.printf("HTTP Status: %d\n", statusCode);

            String response = http.getString();

            Serial.println("Server response:");
            Serial.println(response);

            if (statusCode == HTTP_CODE_OK) {

                JsonDocument doc;

                DeserializationError error =
                    deserializeJson(doc, response);

                if (!error) {

                    bool serverSuccess =
                        doc["success"] | false;

                    const char* transcript =
                        doc["text"] | "";

                    if (serverSuccess && strlen(transcript) > 0) {

                        Serial.println();
                        Serial.println("==========================");
                        Serial.println(" SPEECH RECOGNITION");
                        Serial.println("==========================");

                        Serial.println(transcript);

                        Serial.println("==========================");

                        success = true;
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

        return success;
    }
};

#endif
