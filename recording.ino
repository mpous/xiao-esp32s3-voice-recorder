/* 
 * WAV Recorder for Seeed XIAO ESP32S3 Sense 
 * Interactive labeling and recording
*/

#include <ESP_I2S.h>
#include "FS.h"
#include "SD.h"
#include "SPI.h"

// make changes as needed
#define RECORD_TIME   20  // seconds per recording
#define SAMPLE_RATE 16000U
#define SAMPLE_BITS 16
#define WAV_HEADER_SIZE 44
#define VOLUME_GAIN 2

I2SClass I2S;

void setup() {
  Serial.begin(115200);
  delay(1000);
  Serial.println("\n=== WAV Recorder for XIAO ESP32S3 Sense ===");
  
  // Configure I2S for PDM microphone on XIAO ESP32S3 Sense
  // Pin 42 = CLK, Pin 41 = DATA
  I2S.setPinsPdmRx(42, 41);
  
  // Begin I2S in PDM RX mode - CORRECTED CONFIGURATION
  if (!I2S.begin(I2S_MODE_PDM_RX, SAMPLE_RATE, I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_MONO)) {
    Serial.println("Failed to initialize I2S!");
    while (1) ;
  }
  Serial.println("✓ I2S initialized successfully");
  
  // Initialize SD card - XIAO ESP32S3 uses pin 21 for CS
  Serial.println("Attempting to mount SD card...");
  if(!SD.begin(21)){
    Serial.println("SD.begin(21) failed, trying with SPI parameters...");
    
    // Try with explicit SPI pins (SCK=7, MISO=8, MOSI=9, CS=21)
    SPIClass spi = SPIClass(FSPI);
    spi.begin(7, 8, 9, 21);
    
    if(!SD.begin(21, spi)){
      Serial.println("Failed to mount SD Card!");
      Serial.println("Possible issues:");
      Serial.println("1. SD card not inserted properly");
      Serial.println("2. SD card not formatted as FAT32");
      Serial.println("3. SD card incompatible");
      Serial.println("4. Faulty SD card slot");
      while (1) ;
    }
  }
  Serial.println("✓ SD Card mounted successfully");
  
  // Check PSRAM
  if (!psramFound()) {
    Serial.println("PSRAM not found! Please enable PSRAM in Arduino IDE.");
    Serial.println("Tools -> PSRAM -> OPI PSRAM");
    while (1) ;
  }
  Serial.printf("✓ PSRAM size: %d bytes\n", ESP.getPsramSize());
  Serial.printf("✓ Free PSRAM: %d bytes\n\n", ESP.getFreePsram());
  
  // Test microphone
  test_microphone();
  
  Serial.println("System ready!");
  Serial.println("========================================\n");
}

void loop() {
  String label = "";
  
  // Step 1: Ask for label
  Serial.println("Enter label for this recording:");
  Serial.println("(Type the label and press Enter)");
  
  // Wait for user input
  while (Serial.available() == 0) {
    delay(100); // Wait for input
  }
  
  // Read the label from Serial
  label = Serial.readStringUntil('\n');
  label.trim(); // Remove whitespace
  
  // Validate label
  if (label.length() == 0) {
    Serial.println("Error: Label cannot be empty!\n");
    return;
  }
  
  // Remove invalid characters for filename
  label.replace(" ", "_");
  label.replace("/", "_");
  label.replace("\\", "_");
  
  Serial.println("----------------------------------------");
  Serial.printf("Label: %s\n", label.c_str());
  Serial.printf("Recording time: %d seconds\n", RECORD_TIME);
  Serial.println("----------------------------------------");
  
  // Step 2: Countdown before recording
  Serial.println("\nGet ready!");
  for (int i = 3; i > 0; i--) {
    Serial.printf("%d...\n", i);
    delay(1000);
  }
  Serial.println("🔴 RECORDING NOW!");
  
  // Step 3: Record with the label as filename
  record_wav(label);
  
  // Step 4: Ready for next recording
  Serial.println("\n========================================");
  Serial.println("Ready for next recording!\n");
  delay(1000);
}

void test_microphone() {
  Serial.println("\nTesting microphone for 2 seconds...");
  
  uint8_t test_buffer[3200]; // 0.1 second of audio
  size_t bytes_read = I2S.readBytes((char*)test_buffer, 3200);
  
  Serial.printf("Read %d bytes\n", bytes_read);
  
  // Check if we're getting non-zero data
  bool hasData = false;
  int16_t maxVal = 0;
  int16_t minVal = 0;
  
  for (int i = 0; i < bytes_read; i += 2) {
    int16_t sample = *(int16_t*)(test_buffer + i);
    if (sample != 0) hasData = true;
    if (sample > maxVal) maxVal = sample;
    if (sample < minVal) minVal = sample;
  }
  
  Serial.printf("Sample range: %d to %d\n", minVal, maxVal);
  
  if (!hasData) {
    Serial.println("⚠️  WARNING: No audio data detected!");
    Serial.println("Check microphone connection on pins 41 & 42");
  } else {
    Serial.println("✓ Microphone is receiving data");
  }
}

void record_wav(String filename)
{
  uint32_t sample_size = 0;
  uint32_t record_size = (SAMPLE_RATE * SAMPLE_BITS / 8) * RECORD_TIME;
  uint8_t *rec_buffer = NULL;
  
  Serial.printf("Ready to start recording ...\n");
  Serial.printf("Recording size: %d bytes\n", record_size);

  // Create filename with .wav extension
  String fullFilename = "/" + filename + ".wav";
  
  File file = SD.open(fullFilename.c_str(), FILE_WRITE);
  if (!file) {
    Serial.println("Failed to open file for writing");
    return;
  }
  
  // Write the header to the WAV file
  uint8_t wav_header[WAV_HEADER_SIZE];
  generate_wav_header(wav_header, record_size, SAMPLE_RATE);
  file.write(wav_header, WAV_HEADER_SIZE);

  // PSRAM malloc for recording
  rec_buffer = (uint8_t *)ps_malloc(record_size);
  if (rec_buffer == NULL) {
    Serial.printf("malloc failed! Requested: %d bytes\n", record_size);
    Serial.printf("Free PSRAM: %d bytes\n", ESP.getFreePsram());
    file.close();
    return;
  }
  Serial.printf("Buffer allocated: %d bytes\n", record_size);

  // Start recording
  Serial.println("Recording started...");
  unsigned long startTime = millis();
  sample_size = I2S.readBytes((char *)rec_buffer, record_size);
  unsigned long endTime = millis();
  
  Serial.printf("⏹️  Recording complete! (%lu ms)\n", endTime - startTime);
  
  if (sample_size == 0) {
    Serial.printf("Record Failed!\n");
    free(rec_buffer);
    file.close();
    return;
  } else {
    Serial.printf("Recorded %d bytes\n", sample_size);
  }

  // Check audio levels
  int16_t maxSample = 0;
  int16_t minSample = 0;
  for (uint32_t i = 0; i < sample_size; i += 2) {
    int16_t sample = *(int16_t *)(rec_buffer + i);
    if (sample > maxSample) maxSample = sample;
    if (sample < minSample) minSample = sample;
  }
  Serial.printf("Audio range: %d to %d\n", minSample, maxSample);

  // Increase volume
  for (uint32_t i = 0; i < sample_size; i += SAMPLE_BITS/8) {
    (*(uint16_t *)(rec_buffer+i)) <<= VOLUME_GAIN;
  }

  // Write data to the WAV file
  Serial.printf("Writing to the file ...\n");
  if (file.write(rec_buffer, record_size) != record_size)
    Serial.printf("Write file Failed!\n");

  free(rec_buffer);
  file.close();
  Serial.printf("The recording is over.\n");
  Serial.printf("✓ Saved as: %s\n", fullFilename.c_str());
  
  // Show file size
  file = SD.open(fullFilename.c_str());
  if (file) {
    Serial.printf("  File size: %d bytes\n", file.size());
    file.close();
  }
  
  // List all files on SD card
  Serial.println("\nAll files on SD card:");
  File root = SD.open("/");
  File entry = root.openNextFile();
  while (entry) {
    if (!entry.isDirectory()) {
      Serial.printf("  %s (%d bytes)\n", entry.name(), entry.size());
    }
    entry = root.openNextFile();
  }
}

void generate_wav_header(uint8_t *wav_header, uint32_t wav_size, uint32_t sample_rate)
{
  // See this for reference: http://soundfile.sapp.org/doc/WaveFormat/
  uint32_t file_size = wav_size + WAV_HEADER_SIZE - 8;
  uint32_t byte_rate = SAMPLE_RATE * SAMPLE_BITS / 8;
  const uint8_t set_wav_header[] = {
    'R', 'I', 'F', 'F', // ChunkID
    file_size, file_size >> 8, file_size >> 16, file_size >> 24, // ChunkSize
    'W', 'A', 'V', 'E', // Format
    'f', 'm', 't', ' ', // Subchunk1ID
    0x10, 0x00, 0x00, 0x00, // Subchunk1Size (16 for PCM)
    0x01, 0x00, // AudioFormat (1 for PCM)
    0x01, 0x00, // NumChannels (1 channel)
    sample_rate, sample_rate >> 8, sample_rate >> 16, sample_rate >> 24, // SampleRate
    byte_rate, byte_rate >> 8, byte_rate >> 16, byte_rate >> 24, // ByteRate
    0x02, 0x00, // BlockAlign
    0x10, 0x00, // BitsPerSample (16 bits)
    'd', 'a', 't', 'a', // Subchunk2ID
    wav_size, wav_size >> 8, wav_size >> 16, wav_size >> 24, // Subchunk2Size
  };
  memcpy(wav_header, set_wav_header, sizeof(set_wav_header));
}
