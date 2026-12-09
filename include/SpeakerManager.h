
#ifndef SPEAKER_MANAGER_H
#define SPEAKER_MANAGER_H

#include <Arduino.h>
#include <WiFi.h>
#include <HTTPClient.h>
#include <driver/i2s.h>

// Pin I2S untuk speaker MAX98357A (bus I2S_NUM_1, terpisah dari mikrofon I2S_NUM_0).
#ifndef I2S_SPEAKER_BCLK
#define I2S_SPEAKER_BCLK 15
#endif
#ifndef I2S_SPEAKER_LRC
#define I2S_SPEAKER_LRC 16
#endif
#ifndef I2S_SPEAKER_DIN
#define I2S_SPEAKER_DIN 17
#endif

class SpeakerManager {

public:

    SpeakerManager()
        : volume(0.5f),
          i2sInstalled(false) {}

    bool begin() {

        if (i2sInstalled) return true;

        i2s_config_t config = {};

        config.mode = (i2s_mode_t)(I2S_MODE_MASTER | I2S_MODE_TX);

        config.sample_rate = 16000;

        config.bits_per_sample = I2S_BITS_PER_SAMPLE_16BIT;

        config.channel_format = I2S_CHANNEL_FMT_ONLY_LEFT;

        config.communication_format = I2S_COMM_FORMAT_STAND_I2S;

        config.intr_alloc_flags = ESP_INTR_FLAG_LEVEL1;

        config.dma_buf_count = 8;

        config.dma_buf_len = 256;

        config.use_apll = false;

        config.tx_desc_auto_clear = true;

        config.fixed_mclk = 0;

        esp_err_t result = i2s_driver_install(
            I2S_NUM_1,
            &config,
            0,
            NULL
        );

        if (result != ESP_OK) {

            Serial.printf("Speaker I2S Driver Error: %d\n", result);

            return false;
        }

        i2s_pin_config_t pinConfig = {};

        pinConfig.bck_io_num = I2S_SPEAKER_BCLK;

        pinConfig.ws_io_num = I2S_SPEAKER_LRC;

        pinConfig.data_out_num = I2S_SPEAKER_DIN;

        pinConfig.data_in_num = I2S_PIN_NO_CHANGE;

        result = i2s_set_pin(I2S_NUM_1, &pinConfig);

        if (result != ESP_OK) {

            Serial.printf("Speaker I2S Pin Error: %d\n", result);

            i2s_driver_uninstall(I2S_NUM_1);

            return false;
        }

        i2s_zero_dma_buffer(I2S_NUM_1);

        i2sInstalled = true;

        Serial.println("SpeakerManager (I2S_NUM_1) ready!");

        return true;
    }

    void setVolume(float v) {

        if (v < 0.0f) v = 0.0f;

        if (v > 1.0f) v = 1.0f;

        volume = v;
    }

    float getVolume() const { return volume; }

    // Streaming pemutaran audio dari URL server.
    // Lewati 44-byte header WAV, baca chunk PCM 16-bit Mono,
    // kalikan volume, lalu kirim langsung ke i2s_write().
    bool playFromUrl(const char* audioUrl, const char* deviceToken) {

        if (!i2sInstalled) {

            Serial.println("SpeakerManager not initialized!");
            return false;
        }

        if (audioUrl == nullptr || strlen(audioUrl) == 0) {

            Serial.println("Invalid audio URL!");
            return false;
        }

        if (WiFi.status() != WL_CONNECTED) {

            Serial.println("WiFi not connected for speaker playback!");
            return false;
        }

        WiFiClient client;
        HTTPClient http;

        http.setConnectTimeout(10000);
        http.setTimeout(30000);

        if (!http.begin(client, audioUrl)) {

            Serial.println("Speaker HTTP begin failed!");
            return false;
        }

        if (deviceToken != nullptr && strlen(deviceToken) > 0) {

            http.addHeader("X-Device-Token", deviceToken);
        }

        Serial.print("Speaker: GET ");
        Serial.println(audioUrl);

        int statusCode = http.GET();

        if (statusCode <= 0) {

            Serial.print("Speaker HTTP Error: ");
            Serial.println(http.errorToString(statusCode));

            http.end();

            return false;
        }

        Serial.printf("Speaker HTTP Status: %d\n", statusCode);

        // Dapatkan stream dari respons.
        Stream* stream = http.getStreamPtr();

        if (stream == nullptr) {

            Serial.println("Speaker: no stream!");

            http.end();

            return false;
        }

        // Lewati 44-byte header WAV.
        uint32_t skipped = 0;

        while (skipped < 44 && stream->available()) {

            stream->read();

            skipped++;
        }

        if (skipped < 44) {

            Serial.println("Speaker: WAV header incomplete!");

            http.end();

            return false;
        }

        // Streaming chunk-by-chunk (512 byte = 256 sampel int16 mono).
        const size_t CHUNK_BYTES = 512;

        uint8_t chunk[CHUNK_BYTES];

        size_t totalPlayed = 0;

        while (stream->available()) {

            int bytesRead = stream->readBytes(chunk, CHUNK_BYTES);

            if (bytesRead <= 0) break;

            // Pastikan jumlah byte genap (align int16).
            size_t sampleCount = bytesRead / sizeof(int16_t);

            size_t usedBytes = sampleCount * sizeof(int16_t);

            int16_t* samples = (int16_t*)chunk;

            // Aplikasi volume software per sampel.
            for (size_t i = 0; i < sampleCount; i++) {

                int32_t scaled = (int32_t)(samples[i] * volume);

                if (scaled > 32767) scaled = 32767;

                if (scaled < -32768) scaled = -32768;

                samples[i] = (int16_t)scaled;
            }

            size_t bytesWritten = 0;

            esp_err_t writeResult = i2s_write(
                I2S_NUM_1,
                chunk,
                usedBytes,
                &bytesWritten,
                portMAX_DELAY
            );

            if (writeResult != ESP_OK) {

                Serial.printf("Speaker i2s_write error: %d\n", writeResult);

                break;
            }

            totalPlayed += bytesWritten;
        }

        // Tunggu sampai semua data terkirim ke DMA.
        i2s_zero_dma_buffer(I2S_NUM_1);

        http.end();

        Serial.printf("Speaker playback finished (%u bytes played).\n",
                      (unsigned int)totalPlayed);

        return true;
    }

    void stop() {

        if (i2sInstalled) {

            i2s_stop(I2S_NUM_1);

            i2s_zero_dma_buffer(I2S_NUM_1);
        }
    }

    ~SpeakerManager() {

        if (i2sInstalled) {

            i2s_driver_uninstall(I2S_NUM_1);

            i2sInstalled = false;
        }
    }

private:

    float volume;

    bool i2sInstalled;
};

#endif
