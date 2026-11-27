# Distributed-Edge-Smart-Building-Automation
# Offline ESP32 Voice-Controlled Light (ESP-SR + ESP-NOW)

An offline, cloud-free voice-controlled switch using an **ESP32-S3** and **INMP441 I2S microphone** to wirelessly toggle an LED/relay on a second ESP32 via **ESP-NOW**.

## How It Works
1. **Wake Word:** Node 1 listens locally for **"HI ESP"** using Espressif's `WakeNet` model.
2. **Voice Command:** Once awake, `MultiNet` listens for **"TURN ON LIGHT"** or **"TURN OFF LIGHT"**.
3. **Wireless Control:** Node 1 transmits `"ON"` or `"OFF"` peer-to-peer via ESP-NOW to Node 2, toggling `GPIO 3`.

## Wiring
- **Node 1 (ESP32-S3 + INMP441 Mic):** `SCK` -> `21`, `WS` -> `10`, `SD` -> `47`, `L/R` -> `GND`, `VDD` -> `3.3V`, `GND` -> `GND`
- **Node 2 (ESP32 + LED):** LED Anode (+) -> `GPIO 3` (with resistor), Cathode (-) -> `GND`

## Setup
1. **Node 2:** Flash `voice_rx.ino` to Node 2, open Serial Monitor (`115200` baud), and verify its MAC address.
2. **Node 1:** Select **ESP32S3 Dev Module** in Arduino IDE, enable **OPI PSRAM**, select a partition scheme with the `model` partition, paste Node 2's MAC into `receiverMAC[]`, and flash `voice_tx.ino`.
3. Say **"HI ESP"**, wait for the prompt, and say **"TURN ON LIGHT"** or **"TURN OFF LIGHT"**.
