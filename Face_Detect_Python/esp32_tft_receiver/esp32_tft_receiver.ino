#include <TFT_eSPI.h>
#include <SPI.h>

TFT_eSPI tft = TFT_eSPI(); 
#define WIDTH 320
#define HEIGHT 240

void setup() {
  Serial.begin(115200);
  tft.init();
  tft.setRotation(1);
  tft.fillScreen(TFT_BLACK);
  tft.setTextColor(TFT_GREEN, TFT_BLACK);
  tft.setTextSize(2);
  tft.setCursor(20, 100);
  tft.println("Waiting for Python stream...");
}

void loop() {
  if (Serial.available()) {
    if (Serial.find("STATUS_WAITING")) {
      tft.fillScreen(TFT_BLACK);
      tft.setCursor(40, 110);
      tft.setTextColor(TFT_YELLOW, TFT_BLACK);
      tft.println("Waiting for Python...");
    }
    else if (Serial.find("STATUS_STARTED")) {
      tft.fillScreen(TFT_BLACK);
      tft.setCursor(60, 110);
      tft.setTextColor(TFT_GREEN, TFT_BLACK);
      tft.println("Streaming started!");
    }
    else if (Serial.find("START")) {
      uint16_t w = read16();
      uint16_t h = read16();
      uint32_t len = read32();

      uint8_t *buffer = (uint8_t *)malloc(len);
      if (buffer) {
        Serial.readBytes(buffer, len);
        tft.pushImage(0, 0, w, h, (uint16_t *)buffer);
        free(buffer);
      }
    }
  }
}

// --- Helper functions ---
uint16_t read16() {
  uint8_t b1 = Serial.read();
  uint8_t b2 = Serial.read();
  return (b1 << 8) | b2;
}

uint32_t read32() {
  uint32_t val = 0;
  val |= ((uint32_t)Serial.read() << 24);
  val |= ((uint32_t)Serial.read() << 16);
  val |= ((uint32_t)Serial.read() << 8);
  val |= ((uint32_t)Serial.read());
  return val;
}
