#include "phonelink.h"
#include <Arduino.h>
#include <BLEDevice.h>
#include <BLEServer.h>
#include "config.h"
#include "console.h"
#include "linkbuf.h"
#include "recipes.h"

namespace {
// Nordic UART service: the phone writes commands to RX, replies are notified on TX
const char* SERVICE_UUID = "6E400001-B5A3-F393-E0A9-E50E24DCCA9E";
const char* RX_UUID = "6E400002-B5A3-F393-E0A9-E50E24DCCA9E";
const char* TX_UUID = "6E400003-B5A3-F393-E0A9-E50E24DCCA9E";

portMUX_TYPE mux = portMUX_INITIALIZER_UNLOCKED;
LineIn in;                         // filled by the Bluetooth task, guarded by mux
TextOut out;                       // loop task only
BLEServer* server = nullptr;
BLECharacteristic* tx = nullptr;
volatile bool connected = false;
volatile uint32_t activityMs = 0;
phonelink::State st = phonelink::OFF;
char last[64];

class ServerEvents : public BLEServerCallbacks {
  void onConnect(BLEServer*) override {
    connected = true;
    activityMs = millis();
  }
  void onDisconnect(BLEServer* s) override {
    connected = false;
    activityMs = millis();
    s->startAdvertising();         // ready for the phone to come back
  }
};

class RxEvents : public BLECharacteristicCallbacks {
  void onWrite(BLECharacteristic* c) override {
    const String v = c->getValue();
    portENTER_CRITICAL(&mux);
    in.add(v.c_str(), v.length(), millis());
    portEXIT_CRITICAL(&mux);
    activityMs = millis();
  }
};

ServerEvents serverEvents;
RxEvents rxEvents;

void reply(const char* text) {
  out.addLine(text);
  if (!last[0]) snprintf(last, sizeof last, "%s", text);
}
}  // namespace

void phonelink::start() {
  if (st != OFF) return;
  in.clear();
  out.clear();
  last[0] = 0;
  connected = false;
  activityMs = millis();
  if (!BLEDevice::init(BLE_NAME)) {
    st = FAILED;
    return;
  }
  server = BLEDevice::createServer();
  server->setCallbacks(&serverEvents);
  BLEService* svc = server->createService(SERVICE_UUID);
  BLECharacteristic* rx =
      svc->createCharacteristic(RX_UUID, BLECharacteristic::PROPERTY_WRITE | BLECharacteristic::PROPERTY_WRITE_NR);
  rx->setCallbacks(&rxEvents);
  tx = svc->createCharacteristic(TX_UUID, BLECharacteristic::PROPERTY_NOTIFY);
  svc->start();
  BLEAdvertising* adv = BLEDevice::getAdvertising();
  adv->addServiceUUID(SERVICE_UUID);   // apps and web pages look for the service
  adv->setScanResponse(true);          // the name goes in the scan response
  BLEDevice::startAdvertising();
  st = WAITING;
}

void phonelink::stop() {
  if (st == OFF) return;
  BLEDevice::deinit(false);            // disconnects; false = can start again later
  server = nullptr;
  tx = nullptr;
  connected = false;
  st = OFF;
}

void phonelink::poll() {
  if (st == OFF || st == FAILED) return;
  st = connected ? CONNECTED : WAITING;

  // One command at a time; the reply goes out over the next few loops
  char line[RECIPE_CODE_MAX + 32];
  portENTER_CRITICAL(&mux);
  const bool got = in.take(line, sizeof line, millis());
  portEXIT_CRITICAL(&mux);
  if (got) {
    last[0] = 0;
    consoleLine(line, reply);
    out.addLine("");               // a blank line ends each reply (the web page waits for it)
  }

  if (!connected) {
    out.clear();
    return;
  }
  if (tx && !out.empty()) {
    const uint16_t mtu = server->getPeerMTU(server->getConnId());
    const size_t size = mtu > 23 ? (mtu - 3 < 180 ? mtu - 3 : 180) : 20;   // one packet's worth
    uint8_t piece[180];
    const size_t n = out.next((char*)piece, size);
    tx->setValue(piece, n);
    tx->notify();
  }
}

phonelink::State phonelink::state() { return st; }
uint32_t phonelink::lastActivityMs() { return activityMs; }
const char* phonelink::lastReply() { return last; }
