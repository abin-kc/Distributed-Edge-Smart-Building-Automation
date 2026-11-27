#include <Arduino.h>
#include <WiFi.h>
#include <esp_now.h>
#include <esp_wifi.h>

#define LED_PIN         3
#define ESPNOW_CHANNEL  1

typedef struct {
  char command[10];
} Message;

Message receivedMessage;

void onDataReceive(const esp_now_recv_info_t *info, const uint8_t *incomingData, int len) {
  if (len < sizeof(Message)) return;

  memcpy(&receivedMessage, incomingData, sizeof(receivedMessage));
  Serial.printf("Received: %s\n", receivedMessage.command);

  if (strcmp(receivedMessage.command, "ON") == 0) {
    digitalWrite(LED_PIN, HIGH);
  } else if (strcmp(receivedMessage.command, "OFF") == 0) {
    digitalWrite(LED_PIN, LOW);
  }
}

void setup() {
  Serial.begin(115200);
  pinMode(LED_PIN, OUTPUT);
  digitalWrite(LED_PIN, LOW);

  WiFi.mode(WIFI_STA);
  WiFi.disconnect();
  esp_wifi_set_channel(ESPNOW_CHANNEL, WIFI_SECOND_CHAN_NONE); // Match Node 1 channel

  Serial.print("Node 2 MAC: ");
  Serial.println(WiFi.macAddress());

  if (esp_now_init() != ESP_OK) {
    Serial.println("ESP-NOW init failed");
    return;
  }

  esp_now_register_recv_cb(onDataReceive);
  Serial.println("Node 2 Ready.");
}

void loop() {
  // Handled automatically by onDataReceive callback
}
