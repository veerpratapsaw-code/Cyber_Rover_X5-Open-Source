#include <WiFi.h>
#include <esp_now.h>
#include <esp_wifi.h>
#include <esp_err.h>

// Receiver ESP32 MAC (30-Pin Micro-USB Rover RX)
uint8_t receiverMAC[] = {
  0xB0, 0xCB, 0xD8, 0xCE, 0x10, 0xD4
};

#define TOTAL_PACKETS 1000
#define TIMEOUT_MS 250
#define PACKET_INTERVAL_MS 100

// Shared packet structure
typedef struct __attribute__((packed)) {
  uint8_t type;       // 1 = PING, 2 = ACK
  uint32_t sequence;
  uint32_t txMicros;
} TestPacket;

volatile bool ackReady = false;
volatile uint32_t ackSequence = 0;
volatile uint32_t ackTimestamp = 0;

uint32_t sequenceNumber = 0;
uint32_t sentPackets = 0;
uint32_t receivedPackets = 0;
uint32_t lostPackets = 0;

uint32_t minRTT = UINT32_MAX;
uint32_t maxRTT = 0;

uint64_t totalRTT = 0;
float jitter = 0;

bool waitingForAck = false;
uint32_t currentSequence = 0;
uint32_t currentSendTime = 0;

uint32_t waitStart = 0;
uint32_t lastSend = 0;

bool finished = false;

// Receive ACK callback
void OnDataRecv(
  const esp_now_recv_info_t *info,
  const uint8_t *incomingData,
  int len
) {
  if (len != sizeof(TestPacket)) return;

  TestPacket packet;
  memcpy(&packet, incomingData, sizeof(packet));

  if (packet.type == 2) {
    ackSequence = packet.sequence;
    ackTimestamp = packet.txMicros;
    ackReady = true;
  }
}

void printStatistics() {
  float average = receivedPackets
    ? (float)totalRTT / receivedPackets
    : 0;

  float successRate = sentPackets
    ? (float)receivedPackets * 100.0 / sentPackets
    : 0;

  Serial.println("\n========== LATENCY STATISTICS ==========");

  Serial.print("Sent packets: ");
  Serial.println(sentPackets);

  Serial.print("Received ACKs: ");
  Serial.println(receivedPackets);

  Serial.print("Lost packets: ");
  Serial.println(lostPackets);

  Serial.print("Success rate: ");
  Serial.print(successRate, 2);
  Serial.println("%");

  Serial.print("Minimum RTT: ");
  if (receivedPackets) Serial.print(minRTT);
  else Serial.print("N/A");
  Serial.println(" us");

  Serial.print("Maximum RTT: ");
  Serial.print(maxRTT);
  Serial.println(" us");

  Serial.print("Average RTT: ");
  Serial.print(average, 2);
  Serial.println(" us");

  Serial.print("Average jitter (EWMA): ");
  Serial.print(jitter, 2);
  Serial.println(" us");

  Serial.println("========================================");
}

void setup() {
  Serial.begin(115200);
  delay(1500);

  Serial.println("\nESP32 ESP-NOW LATENCY TEST");
  Serial.println("TRANSMITTER");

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

  esp_now_register_recv_cb(OnDataRecv);

  // Register receiver as peer
  esp_now_peer_info_t peerInfo = {};

  memcpy(peerInfo.peer_addr, receiverMAC, 6);
  peerInfo.channel = 1;
  peerInfo.ifidx = WIFI_IF_STA;
  peerInfo.encrypt = false;

  result = esp_now_add_peer(&peerInfo);

  if (result != ESP_OK) {
    Serial.print("Peer error: ");
    Serial.println(esp_err_to_name(result));
    return;
  }

  Serial.println("ESP-NOW READY");
  Serial.println("Starting 1000-packet test...\n");

  lastSend = millis() - PACKET_INTERVAL_MS;
}

void loop() {
  if (finished) {
    delay(1000);
    return;
  }

  // Process received acknowledgement
  if (ackReady) {
    ackReady = false;

    if (waitingForAck &&
        ackSequence == currentSequence &&
        ackTimestamp == currentSendTime) {

      uint32_t rtt = micros() - currentSendTime;

      waitingForAck = false;

      receivedPackets++;

      totalRTT += rtt;

      if (rtt < minRTT) minRTT = rtt;
      if (rtt > maxRTT) maxRTT = rtt;

      // RFC-style smoothed RTT variation estimate
      static uint32_t previousRTT = 0;

      if (receivedPackets > 1) {
        uint32_t difference =
          (rtt > previousRTT)
          ? rtt - previousRTT
          : previousRTT - rtt;

        jitter += ((float)difference - jitter) / 16.0;
      }

      previousRTT = rtt;

      Serial.print("Packet ");
      Serial.print(currentSequence);
      Serial.print(" | RTT: ");
      Serial.print(rtt);
      Serial.println(" us");

      if (receivedPackets % 100 == 0) {
        printStatistics();
      }
    }
  }

  // Check ACK timeout
  if (waitingForAck &&
      millis() - waitStart >= TIMEOUT_MS) {

    waitingForAck = false;
    lostPackets++;

    Serial.print("Packet ");
    Serial.print(currentSequence);
    Serial.println(" | TIMEOUT - ACK NOT RECEIVED");
  }

  // Send next packet when ready
  if (!waitingForAck &&
      sentPackets < TOTAL_PACKETS &&
      millis() - lastSend >= PACKET_INTERVAL_MS) {

    TestPacket packet;

    packet.type = 1;
    packet.sequence = ++sequenceNumber;
    packet.txMicros = micros();

    currentSequence = packet.sequence;
    currentSendTime = packet.txMicros;

    ackReady = false;
    waitingForAck = true;
    waitStart = millis();
    lastSend = millis();

    esp_err_t result = esp_now_send(
      receiverMAC,
      (uint8_t *)&packet,
      sizeof(packet)
    );

    if (result == ESP_OK) {
      sentPackets++;
    } else {
      waitingForAck = false;
      lostPackets++;

      Serial.print("Send error: ");
      Serial.println(esp_err_to_name(result));
    }
  }

  // Finish test
  if (sentPackets == TOTAL_PACKETS &&
      !waitingForAck) {

    finished = true;

    Serial.println("\n\nTEST COMPLETED!");
    printStatistics();
  }
}
