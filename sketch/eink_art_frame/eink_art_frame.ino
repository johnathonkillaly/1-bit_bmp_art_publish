#include <Arduino.h>
#include <SD.h>
#include <SPI.h>
#include <esp_system.h>

#include "EPD.h"
#include "EPD_GUI.h"

// ELECROW CrowPanel ESP32 4.2-inch E-Paper HMI display.
// Display SPI pins are defined in the bundled ELECROW EPD_SPI.h file.
const int SCREEN_POWER_PIN = 7;
const int SD_POWER_PIN = 42;

const int ROTARY_DOWN_PIN = 4;
const int ROTARY_UP_PIN = 6;
const int ROTARY_BUTTON_PIN = 5;
const int MENU_BUTTON_PIN = 2;
const int EXIT_BUTTON_PIN = 1;

const int SD_MOSI_PIN = 40;
const int SD_MISO_PIN = 13;
const int SD_SCK_PIN = 39;
const int SD_CS_PIN = 10;

const char *ART_DIRECTORY = "/art";
const size_t DISPLAY_BUFFER_SIZE = EPD_W * EPD_H / 8;
const size_t DISPLAY_ROW_BYTES = EPD_W / 8;
const size_t MAX_ART_FILES = 256;

const unsigned long ART_REFRESH_INTERVAL_MS = 30UL * 60UL * 1000UL;
const unsigned long BUTTON_DEBOUNCE_MS = 75UL;
const unsigned long ROTARY_DEBOUNCE_MS = 50UL;

uint8_t Image_BW[DISPLAY_BUFFER_SIZE];
SPIClass sdSpi(HSPI);

bool sdReady = false;
String artPaths[MAX_ART_FILES];
uint16_t artOrder[MAX_ART_FILES];
size_t artCount = 0;
size_t artOrderPosition = 0;
bool artOrderReady = false;
int currentArtIndex = -1;
unsigned long lastArtRefreshAtMs = 0;

bool lastKnobReading = false;
bool stableKnobReading = false;
unsigned long knobReadingChangedAtMs = 0;
bool lastMenuReading = false;
bool stableMenuReading = false;
unsigned long menuReadingChangedAtMs = 0;
bool lastExitReading = false;
bool stableExitReading = false;
unsigned long exitReadingChangedAtMs = 0;
bool lastRotaryUpReading = false;
bool stableRotaryUpReading = false;
unsigned long rotaryUpReadingChangedAtMs = 0;
bool lastRotaryDownReading = false;
bool stableRotaryDownReading = false;
unsigned long rotaryDownReadingChangedAtMs = 0;

void beginCanvas() {
  Paint_NewImage(Image_BW, EPD_W, EPD_H, ROTATE_0, WHITE);
  EPD_Full(WHITE);
}

void presentCanvas() {
  EPD_Init();
  EPD_Display(Image_BW);
  EPD_Sleep();
}

void renderMessage(const char *line1, const char *line2, const char *line3) {
  beginCanvas();
  EPD_ShowString(74, 74, line1, 24, BLACK);
  EPD_ShowString(48, 142, line2, 16, BLACK);
  EPD_ShowString(48, 172, line3, 16, BLACK);
  presentCanvas();
}

String filenameFromPath(const String &path) {
  int separatorIndex = path.lastIndexOf('/');
  return separatorIndex >= 0 ? path.substring(separatorIndex + 1) : path;
}

bool isEligibleArtPath(const String &path) {
  String filename = filenameFromPath(path);
  String lowercaseFilename = filename;
  lowercaseFilename.toLowerCase();
  return !filename.startsWith(".") &&
         filename.indexOf(',') < 0 &&
         lowercaseFilename.endsWith(".bmp");
}

uint16_t readLittleEndian16(File &file) {
  uint16_t value = file.read();
  value |= static_cast<uint16_t>(file.read()) << 8;
  return value;
}

uint32_t readLittleEndian32(File &file) {
  uint32_t value = readLittleEndian16(file);
  value |= static_cast<uint32_t>(readLittleEndian16(file)) << 16;
  return value;
}

int32_t readSignedLittleEndian32(File &file) {
  return static_cast<int32_t>(readLittleEndian32(file));
}

bool initSdCard() {
  pinMode(SD_POWER_PIN, OUTPUT);
  digitalWrite(SD_POWER_PIN, HIGH);
  delay(10);

  sdSpi.begin(SD_SCK_PIN, SD_MISO_PIN, SD_MOSI_PIN, SD_CS_PIN);
  sdReady = SD.begin(SD_CS_PIN, sdSpi, 20000000);
  if (!sdReady) {
    Serial.println("SD card mount failed.");
    return false;
  }

  Serial.printf("SD card mounted. Size: %llu MB\n", SD.cardSize() / (1024 * 1024));
  return true;
}

void scanArtFiles() {
  artCount = 0;
  artOrderPosition = 0;
  artOrderReady = false;
  currentArtIndex = -1;

  if (!sdReady) {
    return;
  }

  File directory = SD.open(ART_DIRECTORY);
  if (!directory || !directory.isDirectory()) {
    Serial.println("No /art directory found on SD card.");
    return;
  }

  size_t skippedArtFiles = 0;
  File entry = directory.openNextFile();
  while (entry) {
    if (!entry.isDirectory()) {
      String path = entry.name();
      if (!path.startsWith("/")) {
        path = String(ART_DIRECTORY) + "/" + path;
      }
      if (isEligibleArtPath(path)) {
        if (artCount < MAX_ART_FILES) {
          artPaths[artCount++] = path;
        } else {
          skippedArtFiles++;
        }
      }
    }
    entry.close();
    entry = directory.openNextFile();
  }
  directory.close();

  Serial.printf("Found %u BMP art file(s).\n", static_cast<unsigned int>(artCount));
  if (skippedArtFiles > 0) {
    Serial.printf("Skipped %u BMP art file(s); increase MAX_ART_FILES to include them.\n",
                  static_cast<unsigned int>(skippedArtFiles));
  }
}

void shuffleArtOrder() {
  for (size_t index = 0; index < artCount; index++) {
    artOrder[index] = static_cast<uint16_t>(index);
  }

  for (size_t index = artCount; index > 1; index--) {
    size_t swapIndex = static_cast<size_t>(random(static_cast<long>(index)));
    uint16_t temporary = artOrder[index - 1];
    artOrder[index - 1] = artOrder[swapIndex];
    artOrder[swapIndex] = temporary;
  }

  if (artCount > 1 && currentArtIndex >= 0 && artOrder[0] == currentArtIndex) {
    size_t swapIndex = 1 + static_cast<size_t>(random(static_cast<long>(artCount - 1)));
    uint16_t temporary = artOrder[0];
    artOrder[0] = artOrder[swapIndex];
    artOrder[swapIndex] = temporary;
  }

  artOrderPosition = 0;
  artOrderReady = true;
}

bool loadBmpIntoCanvas(const String &path) {
  if (!sdReady) {
    return false;
  }

  File bmp = SD.open(path, FILE_READ);
  if (!bmp) {
    Serial.println("Could not open BMP: " + path);
    return false;
  }

  bool valid = true;
  if (readLittleEndian16(bmp) != 0x4D42) valid = false;
  readLittleEndian32(bmp);
  readLittleEndian32(bmp);
  uint32_t pixelDataOffset = readLittleEndian32(bmp);
  uint32_t dibHeaderSize = readLittleEndian32(bmp);
  int32_t width = readSignedLittleEndian32(bmp);
  int32_t height = readSignedLittleEndian32(bmp);
  uint16_t planes = readLittleEndian16(bmp);
  uint16_t bitsPerPixel = readLittleEndian16(bmp);
  uint32_t compression = readLittleEndian32(bmp);

  if (!valid || dibHeaderSize < 40 || width != EPD_W || abs(height) != EPD_H ||
      planes != 1 || bitsPerPixel != 1 || compression != 0) {
    Serial.println("BMP must be an uncompressed 400x300 1-bit file: " + path);
    bmp.close();
    return false;
  }

  uint32_t paletteOffset = 14 + dibHeaderSize;
  if (!bmp.seek(paletteOffset)) {
    bmp.close();
    return false;
  }

  uint8_t palette[8];
  if (bmp.read(palette, sizeof(palette)) != sizeof(palette)) {
    bmp.close();
    return false;
  }

  int palette0Brightness = palette[0] + palette[1] + palette[2];
  int palette1Brightness = palette[4] + palette[5] + palette[6];
  bool invertBits = palette1Brightness < palette0Brightness;
  const uint32_t paddedSourceRowBytes = (DISPLAY_ROW_BYTES + 3) & ~3U;
  const uint32_t requiredBytes = pixelDataOffset + paddedSourceRowBytes * EPD_H;

  if (bmp.size() < requiredBytes) {
    Serial.println("BMP pixel data is truncated: " + path);
    bmp.close();
    return false;
  }

  beginCanvas();
  bool bottomUp = height > 0;
  for (uint16_t destinationRow = 0; destinationRow < EPD_H; destinationRow++) {
    uint16_t sourceRow = bottomUp ? EPD_H - destinationRow - 1 : destinationRow;
    if (!bmp.seek(pixelDataOffset + sourceRow * paddedSourceRowBytes)) {
      bmp.close();
      return false;
    }

    uint8_t *destination = Image_BW + destinationRow * DISPLAY_ROW_BYTES;
    if (bmp.read(destination, DISPLAY_ROW_BYTES) != DISPLAY_ROW_BYTES) {
      bmp.close();
      return false;
    }

    if (invertBits) {
      for (size_t byteIndex = 0; byteIndex < DISPLAY_ROW_BYTES; byteIndex++) {
        destination[byteIndex] = ~destination[byteIndex];
      }
    }
  }

  bmp.close();
  return true;
}

bool renderArt() {
  if (artCount == 0) {
    currentArtIndex = -1;
    renderMessage("No art found", "Copy BMP files to /art", "then press EXIT to rescan.");
    return false;
  }

  if (!artOrderReady || artOrderPosition >= artCount) {
    shuffleArtOrder();
  }

  for (size_t attempt = 0; attempt < artCount; attempt++) {
    if (artOrderPosition >= artCount) {
      shuffleArtOrder();
    }

    int candidate = static_cast<int>(artOrder[artOrderPosition++]);
    if (loadBmpIntoCanvas(artPaths[candidate])) {
      currentArtIndex = candidate;
      Serial.println("Displaying art: " + artPaths[candidate]);
      presentCanvas();
      return true;
    }
  }

  Serial.println("No valid BMP art files could be loaded.");
  currentArtIndex = -1;
  renderMessage("No valid BMPs", "Use 400x300 1-bit BMP", "files in /art.");
  return false;
}

bool buttonPressed(int pin, bool &lastReading, bool &stableReading,
                   unsigned long &readingChangedAtMs, unsigned long debounceMs) {
  bool reading = digitalRead(pin) == LOW;
  if (reading != lastReading) {
    lastReading = reading;
    readingChangedAtMs = millis();
  }

  if (millis() - readingChangedAtMs >= debounceMs && reading != stableReading) {
    stableReading = reading;
    return stableReading;
  }
  return false;
}

bool knobPressed() {
  return buttonPressed(ROTARY_BUTTON_PIN, lastKnobReading, stableKnobReading,
                       knobReadingChangedAtMs, BUTTON_DEBOUNCE_MS);
}

bool menuPressed() {
  return buttonPressed(MENU_BUTTON_PIN, lastMenuReading, stableMenuReading,
                       menuReadingChangedAtMs, BUTTON_DEBOUNCE_MS);
}

bool exitPressed() {
  return buttonPressed(EXIT_BUTTON_PIN, lastExitReading, stableExitReading,
                       exitReadingChangedAtMs, BUTTON_DEBOUNCE_MS);
}

bool rotaryUp() {
  return buttonPressed(ROTARY_UP_PIN, lastRotaryUpReading, stableRotaryUpReading,
                       rotaryUpReadingChangedAtMs, ROTARY_DEBOUNCE_MS);
}

bool rotaryDown() {
  return buttonPressed(ROTARY_DOWN_PIN, lastRotaryDownReading, stableRotaryDownReading,
                       rotaryDownReadingChangedAtMs, ROTARY_DEBOUNCE_MS);
}

void setup() {
  Serial.begin(115200);
  delay(100);
  Serial.println("\nStarting 1-bit BMP art frame.");

  pinMode(SCREEN_POWER_PIN, OUTPUT);
  digitalWrite(SCREEN_POWER_PIN, HIGH);
  EPD_GPIOInit();

  pinMode(ROTARY_DOWN_PIN, INPUT);
  pinMode(ROTARY_UP_PIN, INPUT);
  pinMode(ROTARY_BUTTON_PIN, INPUT);
  pinMode(MENU_BUTTON_PIN, INPUT);
  pinMode(EXIT_BUTTON_PIN, INPUT);

  randomSeed(esp_random());
  initSdCard();
  scanArtFiles();
  renderArt();
  lastArtRefreshAtMs = millis();
}

void loop() {
  bool advanceRequested = knobPressed() || menuPressed() || rotaryUp() || rotaryDown();
  bool rescanRequested = exitPressed();

  if (rescanRequested) {
    Serial.println("Rescanning SD card.");
    scanArtFiles();
    advanceRequested = true;
  }

  if (advanceRequested || millis() - lastArtRefreshAtMs >= ART_REFRESH_INTERVAL_MS) {
    lastArtRefreshAtMs = millis();
    renderArt();
  }

  delay(20);
}
