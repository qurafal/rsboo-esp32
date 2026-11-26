
#ifndef AUDIO_MANAGER_H
#define AUDIO_MANAGER_H

#include <Arduino.h>
#include <driver/i2s.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <esp_heap_caps.h>

class AudioManager {

public:

    // =========================================
    // AUDIO CONFIGURATION
    // =========================================

    static constexpr int SAMPLE_RATE = 16000;
    static constexpr int FRAME_SIZE = 320;       // 20 ms
    static constexpr int PREBUFFER_SIZE = 4800;  // 300 ms

    static constexpr int SILENCE_FRAMES = 75;    // 1.5 s
    static constexpr int MIN_SPEECH_FRAMES = 25; // 500 ms

    static constexpr int MAX_RECORD_SECONDS = 4;

    static constexpr int WAV_HEADER_SIZE = 44;

    static constexpr int MAX_SAMPLES =
        SAMPLE_RATE * MAX_RECORD_SECONDS;

    // =========================================
    // I2S PIN CONFIGURATION
    // =========================================

    static constexpr int I2S_BCLK = 4;
    static constexpr int I2S_WS = 5;
    static constexpr int I2S_SD = 6;

    // =========================================
    // CONSTRUCTOR
    // =========================================

    AudioManager() {}

    // =========================================
    // INITIALIZATION
    // =========================================

    bool begin() {

        Serial.println("Initializing AudioManager...");

                size_t bufferSize =
            WAV_HEADER_SIZE + MAX_SAMPLES * sizeof(int16_t);

        // Prioritaskan PSRAM
        if (psramFound()) {

            audioBuffer = (uint8_t*)heap_caps_malloc(
                bufferSize,
                MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT
            );

        }

        // Jika PSRAM tidak tersedia atau alokasi gagal,
        // gunakan RAM internal
        if (audioBuffer == nullptr) {

            audioBuffer = (uint8_t*)heap_caps_malloc(
                bufferSize,
                MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT
            );
        }

        if (audioBuffer == nullptr) {

            Serial.println("Audio buffer allocation failed!");

            Serial.printf(
                "Requested: %u bytes\n",
                (unsigned int)bufferSize
            );

            Serial.printf(
                "Free Heap: %u bytes\n",
                ESP.getFreeHeap()
            );

            Serial.printf(
                "Largest Block: %u bytes\n",
                heap_caps_get_largest_free_block(MALLOC_CAP_8BIT)
            );

            return false;
        }

        Serial.printf(
            "Audio buffer allocated: %u bytes\n",
            (unsigned int)bufferSize
        );

        if (audioBuffer == nullptr) {

            Serial.println("Audio buffer allocation failed!");

            return false;
        }

        i2s_config_t config = {};

        config.mode = (i2s_mode_t)(
            I2S_MODE_MASTER | I2S_MODE_RX
        );

        config.sample_rate = SAMPLE_RATE;

        config.bits_per_sample =
            I2S_BITS_PER_SAMPLE_32BIT;

        config.channel_format =
            I2S_CHANNEL_FMT_ONLY_LEFT;

        config.communication_format =
            I2S_COMM_FORMAT_STAND_I2S;

        config.intr_alloc_flags = ESP_INTR_FLAG_LEVEL1;

        config.dma_buf_count = 8;

        config.dma_buf_len = 256;

        config.use_apll = false;

        config.tx_desc_auto_clear = false;

        config.fixed_mclk = 0;

        esp_err_t result = i2s_driver_install(
            I2S_NUM_0,
            &config,
            0,
            NULL
        );

        if (result != ESP_OK) {

            Serial.printf(
                "I2S Driver Error: %d\n",
                result
            );

            return false;
        }

        i2s_pin_config_t pinConfig = {};

        pinConfig.bck_io_num = I2S_BCLK;
        pinConfig.ws_io_num = I2S_WS;

        pinConfig.data_out_num = I2S_PIN_NO_CHANGE;
        pinConfig.data_in_num = I2S_SD;

        result = i2s_set_pin(
            I2S_NUM_0,
            &pinConfig
        );

        if (result != ESP_OK) {

            Serial.printf(
                "I2S Pin Error: %d\n",
                result
            );

            return false;
        }

        i2s_zero_dma_buffer(I2S_NUM_0);

        reset();

        Serial.println("AudioManager Ready!");

        return true;
    }

    // =========================================
    // MAIN PROCESS
    // =========================================

    void process() {

        if (audioReady) return;

        int32_t rawBuffer[FRAME_SIZE];

        size_t bytesRead = 0;

        esp_err_t result = i2s_read(
            I2S_NUM_0,
            rawBuffer,
            sizeof(rawBuffer),
            &bytesRead,
            pdMS_TO_TICKS(100)
        );

        if (result != ESP_OK) return;

        int count = bytesRead / sizeof(int32_t);

        if (count != FRAME_SIZE) return;

        int16_t frame[FRAME_SIZE];

        // =====================================
        // CONVERT I2S TO PCM 16-BIT
        // =====================================

        for (int i = 0; i < FRAME_SIZE; i++) {

            frame[i] = (int16_t)(
                rawBuffer[i] >> 16
            );
        }

        // =====================================
        // CALCULATE RMS
        // =====================================

        double sum = 0;

        for (int i = 0; i < FRAME_SIZE; i++) {

            double value = frame[i];

            sum += value * value;
        }

        float rms = sqrt(
            sum / FRAME_SIZE
        );

        // =====================================
        // VOICE DETECTION
        // =====================================

        if (!recording) {

            // Adaptasi noise saat kondisi hening
            noiseFloor = (
                0.98f * noiseFloor +
                0.02f * rms
            );

            float threshold = max(
                450.0f,
                noiseFloor * 3.0f
            );

            // Simpan audio ke circular pre-buffer
            for (int i = 0; i < FRAME_SIZE; i++) {

                preBuffer[preIndex] = frame[i];

                preIndex++;

                if (preIndex >= PREBUFFER_SIZE) {
                    preIndex = 0;
                }
            }

            if (rms > threshold) {

                startRecording();

                // Frame saat ini sudah masuk ke pre-buffer.
                // Tidak perlu appendFrame() lagi.

                speechFrames++;

                Serial.println("Voice Detected!");
            }
        }

        // =====================================
        // RECORDING PROCESS
        // =====================================

        else {

            float threshold = max(
                350.0f,
                noiseFloor * 2.0f
            );

            appendFrame(frame, FRAME_SIZE);

            if (rms > threshold) {

                silenceFrames = 0;

                speechFrames++;

            } else {

                silenceFrames++;
            }

            // =================================
            // STOP CONDITIONS
            // =================================

            if (
                silenceFrames >= SILENCE_FRAMES ||
                sampleCount >= MAX_SAMPLES
            ) {

                finishRecording();
            }
        }
    }

    // =========================================
    // RECORDING STATUS
    // =========================================

    bool isReady() const {
        return audioReady;
    }

    bool isRecording() const {
        return recording;
    }

    // =========================================
    // GET WAV DATA
    // =========================================

    uint8_t* getWavData() {

        return audioBuffer;
    }

    size_t getWavSize() const {

        return WAV_HEADER_SIZE +
               sampleCount * sizeof(int16_t);
    }

    // =========================================
    // RESET AFTER UPLOAD
    // =========================================

    void reset() {

    recording = false;
    audioReady = false;

    sampleCount = 0;

    preIndex = 0;

    silenceFrames = 0;
    speechFrames = 0;

    noiseFloor = 180.0f;

    // Bersihkan pre-buffer agar rekaman sebelumnya
    // tidak tercampur dengan rekaman berikutnya.
    memset(preBuffer, 0, sizeof(preBuffer));

    // Bersihkan header WAV.
    if (audioBuffer != nullptr) {
        memset(audioBuffer, 0, WAV_HEADER_SIZE);
        }
    }

    // =========================================
    // DESTRUCTOR
    // =========================================

    ~AudioManager() {

        if (audioBuffer != nullptr) {
            free(audioBuffer);
        }

        i2s_driver_uninstall(I2S_NUM_0);
    }

private:

    uint8_t* audioBuffer = nullptr;

    // =========================================
    // PRE-BUFFER
    // =========================================

    int16_t preBuffer[PREBUFFER_SIZE];

    int preIndex = 0;

    // =========================================
    // STATE
    // =========================================

    bool recording = false;

    bool audioReady = false;

    int sampleCount = 0;

    int silenceFrames = 0;

    int speechFrames = 0;

    float noiseFloor = 180.0f;

    // =========================================
    // START RECORDING
    // =========================================

    void startRecording() {

        recording = true;

        audioReady = false;

        sampleCount = 0;

        silenceFrames = 0;

        speechFrames = 0;

        // Copy pre-buffer secara kronologis
        for (int i = 0; i < PREBUFFER_SIZE; i++) {

            int index = (
                preIndex + i
            ) % PREBUFFER_SIZE;

            appendSample(preBuffer[index]);
        }
    }

    // =========================================
    // APPEND AUDIO FRAME
    // =========================================

    void appendFrame(
        const int16_t* frame,
        int count
    ) {

        for (int i = 0; i < count; i++) {

            appendSample(frame[i]);
        }
    }

    // =========================================
    // APPEND SINGLE SAMPLE
    // =========================================

    void appendSample(int16_t sample) {

        if (sampleCount >= MAX_SAMPLES) return;

        int offset =
            WAV_HEADER_SIZE + sampleCount * 2;

        memcpy(
            audioBuffer + offset,
            &sample,
            sizeof(int16_t)
        );

        sampleCount++;
    }

    // =========================================
    // FINISH RECORDING
    // =========================================

    void finishRecording() {

        recording = false;

        if (speechFrames < MIN_SPEECH_FRAMES) {

            Serial.println("Speech too short!");

            reset();

            return;
        }

        writeWavHeader();

        audioReady = true;

        Serial.println();
        Serial.println("======================");
        Serial.println(" RECORDING COMPLETE");
        Serial.println("======================");

        Serial.print("Duration: ");

        Serial.print(
            (float)sampleCount / SAMPLE_RATE
        );

        Serial.println(" seconds");

        Serial.print("Audio Size: ");

        Serial.println(getWavSize());
    }

    // =========================================
    // WAV HEADER
    // =========================================

    void writeWavHeader() {

        uint32_t dataSize =
            sampleCount * sizeof(int16_t);

        uint32_t fileSize = dataSize + 36;

        uint32_t byteRate = SAMPLE_RATE * 2;

        uint32_t subChunkSize = 16;

        uint16_t audioFormat = 1;

        uint16_t channels = 1;

        uint16_t blockAlign = 2;

        uint16_t bitsPerSample = 16;

        memcpy(audioBuffer, "RIFF", 4);

        memcpy(audioBuffer + 4, &fileSize, 4);

        memcpy(audioBuffer + 8, "WAVE", 4);

        memcpy(audioBuffer + 12, "fmt ", 4);

        memcpy(audioBuffer + 16, &subChunkSize, 4);

        memcpy(audioBuffer + 20, &audioFormat, 2);

        memcpy(audioBuffer + 22, &channels, 2);

        uint32_t sampleRate = SAMPLE_RATE;

        memcpy(audioBuffer + 24, &sampleRate, 4);

        memcpy(audioBuffer + 28, &byteRate, 4);

        memcpy(audioBuffer + 32, &blockAlign, 2);

        memcpy(audioBuffer + 34, &bitsPerSample, 2);

        memcpy(audioBuffer + 36, "data", 4);

        memcpy(audioBuffer + 40, &dataSize, 4);
    }
};

#endif
