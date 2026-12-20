// Fixed-channel bench receiver. Export counts only; release every driver buffer.
#include <Arduino.h>
#include <esp_ieee802154.h>

static constexpr uint8_t channel = 15;
static portMUX_TYPE guard = portMUX_INITIALIZER_UNLOCKED;
static uint32_t frames = 0;
static esp_err_t startup;

extern "C" void esp_ieee802154_receive_done(uint8_t* frame, esp_ieee802154_frame_info_t* info) {
    if (info && info->channel == channel) {
        portENTER_CRITICAL_ISR(&guard);
        ++frames;
        portEXIT_CRITICAL_ISR(&guard);
    }
    esp_ieee802154_receive_handle_done(frame);
}

void setup() {
    Serial.begin(115200);
    startup = esp_ieee802154_enable();
    if (startup == ESP_OK) startup = esp_ieee802154_set_channel(channel);
    if (startup == ESP_OK) startup = esp_ieee802154_set_promiscuous(true);
    if (startup == ESP_OK) startup = esp_ieee802154_set_rx_when_idle(true);
    if (startup == ESP_OK) startup = esp_ieee802154_receive();
}

void loop() {
    delay(1000);
    portENTER_CRITICAL(&guard);
    const uint32_t count = frames;
    portEXIT_CRITICAL(&guard);
    Serial.printf("IEEE802154,channel=%u,startup=%d,frames=%lu\n", channel, startup,
                  static_cast<unsigned long>(count));
}
