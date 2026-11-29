#include <WiFi.h>
#include <esp_now.h>
#include <esp_wifi.h>
#include <esp_err.h>

// Transmitter ESP32 MAC (38-Pin Type-C Ground TX)
uint8_t transmitterMAC[] = {
  0x08, 0xF9, 0xE0, 0x9D, 0xF1, 0xC4
};

typedef struct __attribute__((packed)) {
  uint8_t type;
  uint32_t sequence;
  uint32_t txMicros;
} TestPacket;

volatile bool pendingACK = false;

TestPacket ackPacket;
uint8_t senderMAC[6];

uint32_t receivedCount = 0;

// Receive callback
void OnDataRecv(
  const esp_now_recv_info_t *info,
  const uint8_t *incomingData,
  int len
) {
  if (len != sizeof(TestPacket)) return;

  TestPacket packet;
  memcpy(&packet, incomingData, sizeof(packet));

  if (packet.type != 1) return;

  // Prepare ACK
  ackPacket.type = 2;
  ackPacket.sequence = packet.sequence;
  ackPacket.txMicros = packet.txMicros;

  memcpy(senderMAC, info->src_addr, 6);

  receivedCount++;
  pendingACK = true;
}

void setup() {
  Serial.begin(115200);
  delay(1500);

  Serial.println("\nESP32 ESP-NOW LATENCY TEST");
  Serial.println("RECEIVER");

  WiFi.mode(WIFI_STA);
  WiFi.setSleep(false);
  delay(300);

  esp_err_t result = esp_wifi_set_channel(
    1, WIFI_SECOND_CHAN_NONE
  );

  if (result != ESP_OK) {
    Serial.println("Channel setup failed!");
    return;
  }

  result = esp_now_init();

  if (result != ESP_OK) {
    Serial.print("ESP-NOW init failed: ");
    Serial.println(esp_err_to_name(result));
    return;
  }

  // Register transmitter as peer
  esp_now_peer_info_t peerInfo = {};

  memcpy(peerInfo.peer_addr, transmitterMAC, 6);
  peerInfo.channel = 1;
  peerInfo.ifidx = WIFI_IF_STA;
  peerInfo.encrypt = false;

  result = esp_now_add_peer(&peerInfo);

  if (result != ESP_OK) {
    Serial.print("Peer error: ");
    Serial.println(esp_err_to_name(result));
    return;
  }

  esp_now_register_recv_cb(OnDataRecv);

  Serial.println("ESP-NOW READY");
  Serial.println("Waiting for PING packets...\n");
}

void loop() {
  if (pendingACK) {

    pendingACK = false;

    esp_err_t result = esp_now_send(
      senderMAC,
      (uint8_t *)&ackPacket,
      sizeof(ackPacket)
    );

    if (result == ESP_OK) {
      Serial.print("PING received: ");
      Serial.print(ackPacket.sequence);
      Serial.println(" | ACK submitted");
    } else {
      Serial.print("ACK send error: ");
      Serial.println(esp_err_to_name(result));
    }
  }

  delay(1);
}
