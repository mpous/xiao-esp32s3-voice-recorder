/* Edge Impulse Arduino examples
 * Modified for XIAO ESP32S3 Sense using ESP_I2S library
 */

// If your target is limited in memory remove this macro to save 10K RAM
#define EIDSP_QUANTIZE_FILTERBANK   0

/* Includes ---------------------------------------------------------------- */
#include <model_inferencing.h>
#include <ESP_I2S.h>  // Using ESP_I2S instead of driver/i2s.h

// ========== LED Configuration ==========
#define LED_GREEN_PIN 21  // Green LED
#define LED_RED_PIN 15    // Red LED
#define CONFIDENCE_THRESHOLD 0.6  // 60% confidence threshold
// =======================================

#define SAMPLE_RATE 16000U
#define SAMPLE_BITS 16

I2SClass I2S;

/** Audio buffer */
typedef struct {
    int16_t *buffer;
    uint32_t buf_count;
    uint32_t n_samples;
} inference_t;

static inference_t inference;
static bool debug_nn = false;

/**
 * @brief      Arduino setup function
 */
void setup()
{
    Serial.begin(115200);
    delay(1000);
    Serial.println("\n=== Edge Impulse Inferencing - XIAO ESP32S3 Sense ===");

    // ========== Initialize LEDs ==========
    pinMode(LED_GREEN_PIN, OUTPUT);
    pinMode(LED_RED_PIN, OUTPUT);
    digitalWrite(LED_GREEN_PIN, LOW);
    digitalWrite(LED_RED_PIN, LOW);
    
    // Test LEDs
    Serial.println("Testing LEDs...");
    for (int i = 0; i < 2; i++) {
        digitalWrite(LED_GREEN_PIN, HIGH);
        delay(150);
        digitalWrite(LED_GREEN_PIN, LOW);
        digitalWrite(LED_RED_PIN, HIGH);
        delay(150);
        digitalWrite(LED_RED_PIN, LOW);
    }
    Serial.println("✓ LEDs initialized (Green: 21, Red: 15)");

    // Print model info
    ei_printf("\nInferencing settings:\n");
    ei_printf("\tInterval: %.5f ms\n", (float)EI_CLASSIFIER_INTERVAL_MS);
    ei_printf("\tFrame size: %d\n", EI_CLASSIFIER_DSP_INPUT_FRAME_SIZE);
    ei_printf("\tSample length: %d ms\n", EI_CLASSIFIER_RAW_SAMPLE_COUNT / 16);
    ei_printf("\tNo. of classes: %d\n", sizeof(ei_classifier_inferencing_categories) / 
              sizeof(ei_classifier_inferencing_categories[0]));

    // Initialize model
    run_classifier_init();
    
    // Initialize I2S PDM microphone (SAME AS WORKING RECORDER)
    if (microphone_inference_start(EI_CLASSIFIER_RAW_SAMPLE_COUNT) == false) {
        ei_printf("ERR: Failed to setup audio sampling\r\n");
        while(1);
    }

    ei_printf("\n✓ Ready! Listening for magic words...\n");
    ei_printf("Recording 1 second, then running inference...\n\n");
}

/**
 * @brief      Main loop - reads 1 second of audio and runs inference
 */
void loop()
{
    ei_printf("--- Recording audio for 1 second ---\n");
    
    // Read 1 second of audio data
    bool m = microphone_inference_record();
    if (!m) {
        ei_printf("ERR: Failed to record audio\n");
        delay(1000);
        return;
    }

    ei_printf("✓ Audio captured (%d samples), running inference...\n", inference.buf_count);

    // Run inference
    signal_t signal;
    signal.total_length = EI_CLASSIFIER_RAW_SAMPLE_COUNT;
    signal.get_data = &microphone_audio_signal_get_data;
    ei_impulse_result_t result = {0};

    EI_IMPULSE_ERROR r = run_classifier(&signal, &result, debug_nn);
    if (r != EI_IMPULSE_OK) {
        ei_printf("ERR: Failed to run classifier (%d)\n", r);
        return;
    }

    // Process results
    bool patronus_detected = false;
    bool lumus_detected = false;
    float patronus_conf = 0.0;
    float lumus_conf = 0.0;
    float max_conf = 0.0;
    const char* detected_label = "none";
    
    ei_printf("\nPredictions (DSP: %d ms, Classification: %d ms, Anomaly: %d ms):\n",
        result.timing.dsp, result.timing.classification, result.timing.anomaly);
    
    for (size_t ix = 0; ix < EI_CLASSIFIER_LABEL_COUNT; ix++) {
        float confidence = result.classification[ix].value;
        ei_printf("    %s: %.5f", result.classification[ix].label, confidence);
        
        // Track highest confidence
        if (confidence > max_conf) {
            max_conf = confidence;
            detected_label = result.classification[ix].label;
        }
        
        // Check for "patronus"
        if (strcmp(result.classification[ix].label, "patronus") == 0) {
            patronus_conf = confidence;
            if (confidence >= CONFIDENCE_THRESHOLD) {
                patronus_detected = true;
                ei_printf(" ← DETECTED!");
            }
        }
        
        // Check for "lumus"
        if (strcmp(result.classification[ix].label, "lumus") == 0) {
            lumus_conf = confidence;
            if (confidence >= CONFIDENCE_THRESHOLD) {
                lumus_detected = true;
                ei_printf(" ← DETECTED!");
            }
        }
        
        ei_printf("\n");
    }
    
    // Control GREEN LED for PATRONUS
    if (patronus_detected) {
        digitalWrite(LED_GREEN_PIN, HIGH);
        ei_printf("\nPATRONUS DETECTED! (%.0f%%) - GREEN LED ON\n", patronus_conf * 100);
    } else {
        digitalWrite(LED_GREEN_PIN, LOW);
    }
    
    // Control RED LED for LUMUS
    if (lumus_detected) {
        digitalWrite(LED_RED_PIN, HIGH);
        ei_printf("LUMUS DETECTED! (%.0f%%) - RED LED ON\n", lumus_conf * 100);
    } else {
        digitalWrite(LED_RED_PIN, LOW);
    }
    
    // Print best guess if nothing detected
    if (!patronus_detected && !lumus_detected) {
        ei_printf("\nBest guess: %s (%.0f%%)\n", detected_label, max_conf * 100);
    }

#if EI_CLASSIFIER_HAS_ANOMALY == 1
    ei_printf("Anomaly score: %.3f\n", result.anomaly);
#endif
    
    ei_printf("\n========================================\n\n");
    
    // Small delay before next recording
    delay(100);
}

/**
 * @brief      Init I2S using ESP_I2S library (same as working recorder)
 */
static bool microphone_inference_start(uint32_t n_samples)
{
    // Allocate buffer
    inference.buffer = (int16_t *)malloc(n_samples * sizeof(int16_t));
    
    if (inference.buffer == NULL) {
        ei_printf("ERROR: Failed to allocate %d bytes for audio buffer\n", 
                 n_samples * sizeof(int16_t));
        return false;
    }

    inference.buf_count = 0;
    inference.n_samples = n_samples;

    // Setup I2S - SAME AS WORKING RECORDER
    ei_printf("Initializing I2S PDM microphone...\n");
    
    // Configure I2S for PDM microphone (pins 42 = CLK, 41 = DATA)
    I2S.setPinsPdmRx(42, 41);
    
    // Begin I2S in PDM RX mode
    if (!I2S.begin(I2S_MODE_PDM_RX, SAMPLE_RATE, I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_MONO)) {
        ei_printf("ERROR: Failed to initialize I2S!\n");
        free(inference.buffer);
        return false;
    }
    
    ei_printf("✓ I2S initialized (16kHz, 16-bit, mono PDM)\n");
    
    // Test microphone (like the working recorder does)
    uint8_t test_buffer[3200];
    size_t bytes_read = I2S.readBytes((char*)test_buffer, 3200);
    
    if (bytes_read > 0) {
        // Check for non-zero data
        bool hasData = false;
        int16_t maxVal = 0;
        int16_t minVal = 0;
        
        for (int i = 0; i < bytes_read; i += 2) {
            int16_t sample = *(int16_t*)(test_buffer + i);
            if (sample != 0) hasData = true;
            if (sample > maxVal) maxVal = sample;
            if (sample < minVal) minVal = sample;
        }
        
        ei_printf("✓ Microphone test: Read %d bytes, range %d to %d\n", bytes_read, minVal, maxVal);
        
        if (!hasData) {
            ei_printf("WARN: No audio data detected\n");
        }
    } else {
        ei_printf("WARN: Microphone test read failed\n");
    }
    
    return true;
}

/**
 * @brief      Read 1 second of audio using ESP_I2S library
 */
static bool microphone_inference_record(void)
{
    inference.buf_count = 0;
    
    // Read audio data (SAME METHOD AS WORKING RECORDER)
    size_t bytes_to_read = inference.n_samples * sizeof(int16_t);
    
    ei_printf("Reading %d bytes from microphone...\n", bytes_to_read);
    
    unsigned long startTime = millis();
    size_t bytes_read = I2S.readBytes((char *)inference.buffer, bytes_to_read);
    unsigned long endTime = millis();
    
    ei_printf("Read %d bytes in %lu ms\n", bytes_read, endTime - startTime);
    
    if (bytes_read == 0) {
        ei_printf("ERR: No data from microphone\n");
        return false;
    }
    
    if (bytes_read < bytes_to_read) {
        ei_printf("WARN: Partial read: %d/%d bytes\n", bytes_read, bytes_to_read);
    }
    
    // Check audio levels
    int16_t maxSample = 0;
    int16_t minSample = 0;
    for (uint32_t i = 0; i < bytes_read / 2; i++) {
        int16_t sample = inference.buffer[i];
        if (sample > maxSample) maxSample = sample;
        if (sample < minSample) minSample = sample;
    }
    ei_printf("Audio range: %d to %d\n", minSample, maxSample);
    
    // Apply gain (like the working recorder does)
    for (uint32_t i = 0; i < bytes_read / 2; i++) {
        inference.buffer[i] = inference.buffer[i] * 8;  // 8x gain
    }
    
    inference.buf_count = bytes_read / 2;
    
    return true;
}

/**
 * @brief      Get raw audio signal data
 */
static int microphone_audio_signal_get_data(size_t offset, size_t length, float *out_ptr)
{
    numpy::int16_to_float(&inference.buffer[offset], out_ptr, length);
    return 0;
}

/**
 * @brief      Stop I2S and release buffers
 */
static void microphone_inference_end(void)
{
    I2S.end();
    free(inference.buffer);
}

#if !defined(EI_CLASSIFIER_SENSOR) || EI_CLASSIFIER_SENSOR != EI_CLASSIFIER_SENSOR_MICROPHONE
#error "Invalid model for current sensor."
#endif
