#include <Arduino.h>
#include <esp_chip_info.h>
#include <esp_flash.h>
uint32_t n = 0;
void setup() {
  Serial.begin(115200);
  delay(1500);
}
void loop() {
  esp_chip_info_t ci; esp_chip_info(&ci);
  uint32_t fs = 0; esp_flash_get_size(NULL, &fs);
  Serial.printf("[%lu] Kvadrat hello: %s rev%d cores=%d flash=%luMB psram=%luB free_heap=%lu\n",
    (unsigned long)n++, ESP.getChipModel(), ci.revision / 100, ci.cores,
    (unsigned long)(fs >> 20), (unsigned long)ESP.getPsramSize(), (unsigned long)ESP.getFreeHeap());
  delay(1000);
}
