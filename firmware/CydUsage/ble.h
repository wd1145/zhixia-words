#pragma once
// BLE 单词同步（Nordic UART 服务）—— 供 CydUsage 使用
#include <BLEDevice.h>
#include <BLEServer.h>
#include <BLEUtils.h>
#include <BLE2902.h>
#include "esp_bt.h"
#include "words.h"

#define BLE_NAME "WordDevice"
#define SVC_UUID "6E400001-B5A3-F393-E0A9-E50E24DCCA9E"
#define RX_UUID  "6E400002-B5A3-F393-E0A9-E50E24DCCA9E"
#define TX_UUID  "6E400003-B5A3-F393-E0A9-E50E24DCCA9E"

BLEServer *bleServer = nullptr;
BLECharacteristic *bleTx = nullptr;
bool bleConnected = false;
String rxLine = "";
long rxNeed = -1;
String rxBuf = "";

void bleSendRaw(const uint8_t *p, size_t n) {
  if (!bleConnected || !bleTx) return;
  const size_t CH = 150;
  for (size_t off = 0; off < n; off += CH) {
    size_t k = n - off;
    if (k > CH) k = CH;
    bleTx->setValue((uint8_t *)(p + off), k);
    bleTx->notify();
    delay(8);
  }
}
void bleSend(const String &s) { bleSendRaw((const uint8_t *)s.c_str(), s.length()); }

void bleHandleLine(String line) {
  line.trim();
  if (line.length() == 0) return;
  if (line.startsWith("GET")) {
    File f = SD.open(WORDS_FILE, FILE_READ);
    size_t n = f ? f.size() : 0;
    bleSend("DATA " + String((unsigned)n) + "\n");
    if (f) {
      uint8_t buf[150];
      while (f.available()) { int r = f.read(buf, sizeof(buf)); if (r <= 0) break; bleSendRaw(buf, r); }
      f.close();
    }
  } else if (line.startsWith("PUT")) {
    rxNeed = line.substring(3).toInt();
    rxBuf = "";
  } else if (line.startsWith("DATE")) {
    todayEpoch = line.substring(4).toInt();
    bleSend("OK\n");
  } else if (line.startsWith("PING")) {
    bleSend("PONG\n");
  } else if (line.startsWith("STATE")) {
    File f = SD.open(WORDS_FILE, FILE_READ);
    size_t n = f ? f.size() : 0;
    bleSend("DATA " + String((unsigned)n) + "\n");
    if (f) {
      uint8_t buf[150];
      while (f.available()) { int r = f.read(buf, sizeof(buf)); if (r <= 0) break; bleSendRaw(buf, r); }
      f.close();
    }
  }
}

class BleSrvCB : public BLEServerCallbacks {
  void onConnect(BLEServer *s) override { bleConnected = true; Serial.println("BLE connected"); }
  void onDisconnect(BLEServer *s) override { bleConnected = false; Serial.println("BLE disconnected"); BLEDevice::startAdvertising(); }
};

class BleRxCB : public BLECharacteristicCallbacks {
  void onWrite(BLECharacteristic *c) override {
    std::string v = c->getValue();
    const uint8_t *p = (const uint8_t *)v.data();
    size_t n = v.length();
    for (size_t i = 0; i < n; i++) {
      if (rxNeed >= 0) {
        rxBuf += (char)p[i];
        if ((long)rxBuf.length() >= rxNeed) {
          File f = SD.open(WORDS_FILE, FILE_WRITE);
          if (f) { f.write((const uint8_t *)rxBuf.c_str(), rxBuf.length()); f.close(); }
          wordsLoad();
          rxNeed = -1;
          rxBuf = "";
          bleSend("OK\n");
        }
      } else {
        char ch = (char)p[i];
        if (ch == '\n') { bleHandleLine(rxLine); rxLine = ""; }
        else if (ch != '\r') rxLine += ch;
      }
    }
  }
};

void bleInit() {
  esp_bt_controller_mem_release(ESP_BT_MODE_CLASSIC_BT);   // 只用 BLE，释放经典蓝牙内存
  BLEDevice::init(BLE_NAME);
  bleServer = BLEDevice::createServer();
  bleServer->setCallbacks(new BleSrvCB());
  BLEService *svc = bleServer->createService(SVC_UUID);
  bleTx = svc->createCharacteristic(TX_UUID, BLECharacteristic::PROPERTY_NOTIFY);
  bleTx->addDescriptor(new BLE2902());
  BLECharacteristic *rx = svc->createCharacteristic(RX_UUID,
                         BLECharacteristic::PROPERTY_WRITE | BLECharacteristic::PROPERTY_WRITE_NR);
  rx->setCallbacks(new BleRxCB());
  svc->start();
  BLEAdvertising *adv = BLEDevice::getAdvertising();
  adv->addServiceUUID(SVC_UUID);
  adv->setScanResponse(true);
  BLEDevice::startAdvertising();
  Serial.println("BLE advertising as " BLE_NAME);
}
