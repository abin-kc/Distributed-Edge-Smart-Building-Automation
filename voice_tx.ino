#include <Arduino.h>
#include <WiFi.h>
#include <esp_now.h>
#include <esp_wifi.h>
#include "driver/i2s.h"

// Espressif Speech Recognition (ESP-SR) libraries
#include "esp_afe_sr_iface.h"
#include "esp_afe_sr_models.h"
#include "esp_mn_iface.h"
#include "esp_mn_models.h"
#include "esp_mn_speech_commands.h"
#include "esp_wn_iface.h"
#include "esp_wn_models.h"
#include "model_path.h"

// INMP441 I2S Microphone Pins
#define I2S_PORT        I2S_NUM_0
#define I2S_BCLK_PIN    21
#define I2S_LRC_PIN     10
#define I2S_DIN_PIN     47
#define SAMPLE_RATE     16000

// ESP-NOW Setup (Must match Node 2)
#define ESPNOW_CHANNEL  1
uint8_t receiverMAC[] = {0x68, 0xEE, 0x8F, 0x42, 0x5D, 0x9C};

typedef struct {
  char command[10];
} Message;

Message txMessage;

static const esp_afe_sr_iface_t *afe_handle = nullptr;
static esp_afe_sr_data_t *afe_data = nullptr;
static srmodel_list_t *models = nullptr;
static volatile bool isAwake = false;

// 1. Setup INMP441 I2S Microphone
void initMicrophone() {
  i2s_config_t config = {
    .mode = (i2s_mode_t)(I2S_MODE_MASTER | I2S_MODE_RX),
    .sample_rate = SAMPLE_RATE,
    .bits_per_sample = I2S_BITS_PER_SAMPLE_32BIT,
    .channel_format = I2S_CHANNEL_FMT_ONLY_LEFT,
    .communication_format = I2S_COMM_FORMAT_I2S,
    .intr_alloc_flags = ESP_INTR_FLAG_LEVEL1,
    .dma_buf_count = 8,
    .dma_buf_len = 512,
    .use_apll = false,
    .tx_desc_auto_clear = false,
    .fixed_mclk = 0
  };

  i2s_pin_config_t pins = {
    .bck_io_num = I2S_BCLK_PIN,
    .ws_io_num = I2S_LRC_PIN,
    .data_out_num = I2S_PIN_NO_CHANGE,
    .data_in_num = I2S_DIN_PIN
  };

  ESP_ERROR_CHECK(i2s_driver_install(I2S_PORT, &config, 0, NULL));
  ESP_ERROR_CHECK(i2s_set_pin(I2S_PORT, &pins));
  ESP_ERROR_CHECK(i2s_zero_dma_buffer(I2S_PORT));
}

// 2. Setup ESP-NOW Wireless Link
void initEspNow() {
  WiFi.mode(WIFI_STA);
  WiFi.disconnect();
  ESP_ERROR_CHECK(esp_wifi_set_ps(WIFI_PS_NONE));
  ESP_ERROR_CHECK(esp_wifi_set_channel(ESPNOW_CHANNEL, WIFI_SECOND_CHAN_NONE));
  ESP_ERROR_CHECK(esp_now_init());

  esp_now_peer_info_t peer = {};
  memcpy(peer.peer_addr, receiverMAC, 6);
  peer.channel = ESPNOW_CHANNEL;
  peer.ifidx = WIFI_IF_STA;
  peer.encrypt = false;

  ESP_ERROR_CHECK(esp_now_add_peer(&peer));
}

void sendCommand(const char *cmd) {
  strcpy(txMessage.command, cmd);
  esp_err_t res = esp_now_send(receiverMAC, (uint8_t *)&txMessage, sizeof(txMessage));
  Serial.printf("Sent '%s': %s\n", cmd, res == ESP_OK ? "OK" : "FAIL");
}

// 3. Core 0 Task: Continuously capture audio from mic
void audioFeedTask(void *arg) {
  int chunk = afe_handle->get_feed_chunksize(afe_data);
  int channels = afe_handle->get_feed_channel_num(afe_data);

  int32_t *raw = (int32_t *)malloc(chunk * sizeof(int32_t));
  int16_t *pcm = (int16_t *)malloc(chunk * channels * sizeof(int16_t));

  while (true) {
    size_t bytesRead = 0;
    if (i2s_read(I2S_PORT, raw, chunk * sizeof(int32_t), &bytesRead, portMAX_DELAY) == ESP_OK) {
      for (int i = 0; i < chunk; i++) {
        pcm[i] = (int16_t)(raw[i] >> 16); // Convert 32-bit I2S to 16-bit PCM
      }
      afe_handle->feed(afe_data, pcm);
    }
  }
}

// 4. Core 1 Task: Run Wake Word ("HI ESP") & Command Detection
void speechDetectTask(void *arg) {
  char *mn_name = esp_srmodel_filter(models, ESP_MN_PREFIX, ESP_MN_ENGLISH);
  esp_mn_iface_t *multinet = esp_mn_handle_from_name(mn_name);
  model_iface_data_t *model_data = multinet->create(mn_name, 6000); // 6-sec timeout

  // Register custom voice commands
  ESP_ERROR_CHECK(esp_mn_commands_alloc(multinet, model_data));
  ESP_ERROR_CHECK(esp_mn_commands_add(1, "TURN ON LIGHT"));
  ESP_ERROR_CHECK(esp_mn_commands_add(2, "TURN OFF LIGHT"));
  esp_mn_commands_update();

  Serial.println("Ready! Say 'HI ESP'...");

  while (true) {
    afe_fetch_result_t *res = afe_handle->fetch(afe_data);
    if (!res || res->ret_value == ESP_FAIL) continue;

    // Step 1: Wake word detected
    if (res->wakeup_state == WAKENET_DETECTED) {
      Serial.println("Wake word detected! Say 'TURN ON LIGHT' or 'TURN OFF LIGHT'");
      multinet->clean(model_data);
      isAwake = true;
    }

    // Step 2: Command word detected
    if (isAwake) {
      esp_mn_state_t state = multinet->detect(model_data, res->data);

      if (state == ESP_MN_STATE_DETECTED) {
        esp_mn_results_t *result = multinet->get_results(model_data);
        if (result && result->num > 0) {
          int id = result->command_id[0];
          Serial.printf("Command: %s\n", result->string);

          if (id == 1) sendCommand("ON");
          if (id == 2) sendCommand("OFF");

          isAwake = false;
          afe_handle->enable_wakenet(afe_data);
        }
      } else if (state == ESP_MN_STATE_TIMEOUT) {
        Serial.println("Timeout. Say 'HI ESP' again.");
        isAwake = false;
        afe_handle->enable_wakenet(afe_data);
      }
    }
  }
}

void setup() {
  Serial.begin(115200);
  delay(1500);

  if (!psramFound()) {
    Serial.println("ERROR: Enable PSRAM in Arduino IDE Tools menu!");
    return;
  }

  initMicrophone();
  initEspNow();

  // Load offline speech models into PSRAM
  models = esp_srmodel_init("model");
  afe_config_t *afe_config = afe_config_init("M", models, AFE_TYPE_SR, AFE_MODE_LOW_COST);
  afe_config->memory_alloc_mode = AFE_MEMORY_ALLOC_MORE_PSRAM;

  afe_handle = esp_afe_handle_from_config(afe_config);
  afe_data = afe_handle->create_from_config(afe_config);
  afe_config_free(afe_config);

  // Run audio capture on Core 0 and AI speech recognition on Core 1
  xTaskCreatePinnedToCore(audioFeedTask, "feed", 8 * 1024, NULL, 5, NULL, 0);
  xTaskCreatePinnedToCore(speechDetectTask, "detect", 12 * 1024, NULL, 5, NULL, 1);
}

void loop() {
  vTaskDelay(pdMS_TO_TICKS(1000));
}
