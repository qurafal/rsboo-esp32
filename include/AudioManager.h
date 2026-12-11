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
    // AUDIO & DISTANCE TUNING CONFIGURATION
    // =========================================

    static constexpr int SAMPLE_RATE = 16000;
    static constexpr int FRAME_SIZE = 320;       // 20 ms
    static constexpr int PREBUFFER_SIZE = 4800;  // 300 ms

    // Penguatan digital dari 24-bit I2S ke 16-bit PCM:
    // 16 = 1x (asli, hanya jarak dekat)
    // 14 = 4x (+12 dB, ideal untuk jarak ~50 - 100 cm)
    // 13 = 8x (+18 dB, ideal untuk jarak ~100 - 150 cm)
    static constexpr int GAIN_SHIFT = 14;

    // Ambang batas sensitivitas VAD (setelah GAIN_SHIFT = 14)
    static constexpr float INITIAL_NOISE_FLOOR = 60.0f;
    static constexpr float MIN_START_THRESHOLD = 260.0f; // Turunkan ke 180 jika kurang peka
    static constexpr float MIN_KEEP_THRESHOLD  = 180.0f; // Turunkan ke 130 jika kalimat sering terpotong
    static constexpr float START_SNR_MULT      = 3.0f;   // Harus 3x lebih keras dari noise ruangan
    static constexpr float KEEP_SNR_MULT       = 2.2f;

    // Set true sementara jika ingin melihat angka RMS & NoiseFloor di Serial Monitor
    static constexpr bool DEBUG_VAD_LEVELS = false;

    static constexpr int SILENCE_FRAMES = 75;    // 1.5 s jeda hening sebelum stop
    static constexpr int MIN_SPEECH_FRAMES = 12; // 240 ms minimal suara valid

    static constexpr int MAX_RECORD_SECONDS = 20;
    static constexpr int WAV_HEADER_SIZE = 44;
    static constexpr int MAX_SAMPLES = SAMPLE_RATE * MAX_RECORD_SECONDS;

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

        if (!psramFound()) {
            Serial.println("PSRAM tidak ditemukan! Buffer 20 detik membutuhkan PSRAM.");
            return false;
        }

        audioBuffer = (uint8_t*)heap_caps_malloc(
            bufferSize,
            MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT
        );

        if (audioBuffer == nullptr) {
            Serial.println("PSRAM buffer allocation failed!");
            Serial.printf("Requested: %u bytes\n", (unsigned int)bufferSize);
            Serial.printf("Free Heap: %u bytes\n", ESP.getFreeHeap());
            Serial.printf("Largest Block: %u bytes\n", heap_caps_get_largest_free_block(MALLOC_CAP_8BIT));
            return false;
        }

        Serial.printf("Audio buffer allocated: %u bytes\n", (unsigned int)bufferSize);

        i2s_config_t config = {};
        config.mode = (i2s_mode_t)(I2S_MODE_MASTER | I2S_MODE_RX);
        config.sample_rate = SAMPLE_RATE;
        config.bits_per_sample = I2S_BITS_PER_SAMPLE_32BIT;
        config.channel_format = I2S_CHANNEL_FMT_ONLY_LEFT;
        config.communication_format = I2S_COMM_FORMAT_STAND_I2S;
        config.intr_alloc_flags = ESP_INTR_FLAG_LEVEL1;
        config.dma_buf_count = 8;
        config.dma_buf_len = 256;
        config.use_apll = false;
        config.tx_desc_auto_clear = false;
        config.fixed_mclk = 0;

        esp_err_t result = i2s_driver_install(I2S_NUM_0, &config, 0, NULL);
        if (result != ESP_OK) {
            Serial.printf("I2S Driver Error: %d\n", result);
            return false;
        }

        i2s_pin_config_t pinConfig = {};
        pinConfig.bck_io_num = I2S_BCLK;
        pinConfig.ws_io_num = I2S_WS;
        pinConfig.data_out_num = I2S_PIN_NO_CHANGE;
        pinConfig.data_in_num = I2S_SD;

        result = i2s_set_pin(I2S_NUM_0, &pinConfig);
        if (result != ESP_OK) {
            Serial.printf("I2S Pin Error: %d\n", result);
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
        int32_t tempSamples[FRAME_SIZE];
        int64_t sampleSum = 0;

        // =====================================
        // 1. APPLY DIGITAL GAIN + CLAMPING
        // =====================================

        for (int i = 0; i < FRAME_SIZE; i++) {
            int32_t val = rawBuffer[i] >> GAIN_SHIFT;
            if (val > 32767) val = 32767;
            if (val < -32768) val = -32768;
            tempSamples[i] = val;
            sampleSum += val;
        }

        // =====================================
        // 2. REMOVE DC OFFSET & CALCULATE RMS
        // =====================================

        int32_t dcOffset = (int32_t)(sampleSum / FRAME_SIZE);
        double sumSq = 0.0;

        for (int i = 0; i < FRAME_SIZE; i++) {
            int32_t clean = tempSamples[i] - dcOffset;
            if (clean > 32767) clean = 32767;
            if (clean < -32768) clean = -32768;

            frame[i] = (int16_t)clean;
            double v = (double)clean;
            sumSq += v * v;
        }

        float rms = sqrtf((float)(sumSq / FRAME_SIZE));

        // =====================================
        // 3. VOICE DETECTION
        // =====================================

        if (!recording) {

            float threshold = max(
                MIN_START_THRESHOLD,
                noiseFloor * START_SNR_MULT
            );

            // Hanya update noiseFloor saat benar-benar hening agar suara pelan
            // tidak ikut menaikkan noiseFloor
            if (rms < threshold) {
                noiseFloor = (0.97f * noiseFloor) + (0.03f * rms);
            }

            if (DEBUG_VAD_LEVELS) {
                debugFrameCounter++;
                if (debugFrameCounter >= 25) { // cetak tiap ~500 ms
                    debugFrameCounter = 0;
                    Serial.printf("[VAD IDLE] RMS: %.1f | Noise: %.1f | Thresh: %.1f\n",
                                  rms, noiseFloor, threshold);
                }
            }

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
                speechFrames++;
                Serial.printf("Voice Detected! (RMS: %.1f > Thresh: %.1f)\n", rms, threshold);
            }
        }

        // =====================================
        // 4. RECORDING PROCESS
        // =====================================

        else {

            float threshold = max(
                MIN_KEEP_THRESHOLD,
                noiseFloor * KEEP_SNR_MULT
            );

            appendFrame(frame, FRAME_SIZE);

            if (rms > threshold) {
                silenceFrames = 0;
                speechFrames++;
            } else {
                silenceFrames++;
            }

            if (
                silenceFrames >= SILENCE_FRAMES ||
                sampleCount >= MAX_SAMPLES
            ) {
                finishRecording();
            }
        }
    }

    // =========================================
    // RECORDING STATUS & GETTERS
    // =========================================

    bool isReady() const { return audioReady; }
    bool isRecording() const { return recording; }
    uint8_t* getWavData() { return audioBuffer; }
    size_t getWavSize() const { return WAV_HEADER_SIZE + sampleCount * sizeof(int16_t); }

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
        noiseFloor = INITIAL_NOISE_FLOOR;

        memset(preBuffer, 0, sizeof(preBuffer));

        if (audioBuffer != nullptr) {
            memset(audioBuffer, 0, WAV_HEADER_SIZE);
        }
    }

    ~AudioManager() {
        if (audioBuffer != nullptr) {
            free(audioBuffer);
        }
        i2s_driver_uninstall(I2S_NUM_0);
    }

private:

    uint8_t* audioBuffer = nullptr;
    int16_t preBuffer[PREBUFFER_SIZE];
    int preIndex = 0;

    bool recording = false;
    bool audioReady = false;
    int sampleCount = 0;
    int silenceFrames = 0;
    int speechFrames = 0;
    float noiseFloor = INITIAL_NOISE_FLOOR;
    int debugFrameCounter = 0;

    void startRecording() {
        recording = true;
        audioReady = false;
        sampleCount = 0;
        silenceFrames = 0;
        speechFrames = 0;

        for (int i = 0; i < PREBUFFER_SIZE; i++) {
            int index = (preIndex + i) % PREBUFFER_SIZE;
            appendSample(preBuffer[index]);
        }
    }

    void appendFrame(const int16_t* frame, int count) {
        for (int i = 0; i < count; i++) {
            appendSample(frame[i]);
        }
    }

    void appendSample(int16_t sample) {
        if (sampleCount >= MAX_SAMPLES) return;
        int offset = WAV_HEADER_SIZE + sampleCount * 2;
        memcpy(audioBuffer + offset, &sample, sizeof(int16_t));
        sampleCount++;
    }

    void finishRecording() {
        recording = false;

        if (speechFrames < MIN_SPEECH_FRAMES) {
            Serial.printf("Speech too short! (%d frames)\n", speechFrames);
            reset();
            return;
        }

        writeWavHeader();
        audioReady = true;

        Serial.println("\n======================");
        Serial.println(" RECORDING COMPLETE");
        Serial.println("======================");
        Serial.print("Duration: ");
        Serial.print((float)sampleCount / SAMPLE_RATE);
        Serial.println(" seconds");
        Serial.print("Audio Size: ");
        Serial.println(getWavSize());
    }

    void writeWavHeader() {
        uint32_t dataSize = sampleCount * sizeof(int16_t);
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