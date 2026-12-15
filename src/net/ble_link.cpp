#include "ble_link.h"

#include <NimBLEDevice.h>

#include "config.h"

namespace {

NimBLEServer* gServer = nullptr;
NimBLECharacteristic* gTelemetry = nullptr;
uint16_t gMtu = 23;  // BLE default until the laptop negotiates a bigger one

class ServerCallbacks : public NimBLEServerCallbacks {
  void onConnect(NimBLEServer* server, NimBLEConnInfo& info) override {
    gMtu = server->getPeerMTU(info.getConnHandle());
    Serial.printf("[ble] laptop connected (%s)\n", info.getAddress().toString().c_str());
  }
  void onDisconnect(NimBLEServer*, NimBLEConnInfo&, int reason) override {
    gMtu = 23;
    Serial.printf("[ble] disconnected (reason %d), advertising again\n", reason);
    // advertiseOnDisconnect is on by default, so the node is visible again.
  }
  void onMTUChange(uint16_t mtu, NimBLEConnInfo&) override {
    gMtu = mtu;
    Serial.printf("[ble] MTU %u\n", mtu);
  }
};

ServerCallbacks gCallbacks;

}  // namespace

void BleLink::begin(const char* deviceName) {
  NimBLEDevice::init(deviceName);
  NimBLEDevice::setPower(BLE_TX_POWER_DBM);
  NimBLEDevice::setMTU(BLE_PREFERRED_MTU);

  gServer = NimBLEDevice::createServer();
  gServer->setCallbacks(&gCallbacks, false);

  NimBLEService* svc = gServer->createService(AQ_BLE_SERVICE_UUID);
  gTelemetry = svc->createCharacteristic(AQ_BLE_TELEMETRY_UUID,
                                         NIMBLE_PROPERTY::READ | NIMBLE_PROPERTY::NOTIFY);
  gTelemetry->setValue("{}");
  gServer->start();

  NimBLEAdvertising* adv = NimBLEDevice::getAdvertising();
  adv->addServiceUUID(AQ_BLE_SERVICE_UUID);  // lets the web page filter for it
  adv->setName(deviceName);                  // goes in the scan response
  adv->enableScanResponse(true);
  adv->start();
  Serial.printf("[ble] advertising as \"%s\"\n", deviceName);
}

bool BleLink::connected() const { return gServer != nullptr && gServer->getConnectedCount() > 0; }

uint16_t BleLink::mtu() const { return gMtu; }

void BleLink::publish(const char* json) {
  if (gTelemetry == nullptr) return;
  size_t len = strlen(json);
  if (len + 1 > sizeof pending_) {
    Serial.println(F("[ble] packet too large, not sent"));
    return;
  }
  gTelemetry->setValue(reinterpret_cast<const uint8_t*>(json), len);
  // A packet that was still being sent is replaced: the newest one matters.
  memcpy(pending_, json, len);
  pending_[len] = '\n';
  pendingLen_ = len + 1;
  pendingPos_ = 0;
}

void BleLink::service() {
  if (pendingPos_ >= pendingLen_) return;
  if (!connected()) {
    pendingPos_ = pendingLen_ = 0;
    return;
  }
  // ATT notifications carry MTU - 3 bytes. A few pieces per pass keeps loop()
  // fast while a 23-byte-MTU link still gets a packet out in well under 1 s.
  size_t piece = gMtu > 3 ? gMtu - 3 : 20;
  for (int i = 0; i < 4 && pendingPos_ < pendingLen_; ++i) {
    size_t n = pendingLen_ - pendingPos_;
    if (n > piece) n = piece;
    if (!gTelemetry->notify(reinterpret_cast<const uint8_t*>(pending_ + pendingPos_), n)) {
      return;  // stack buffers full; try the same piece next pass
    }
    pendingPos_ += n;
  }
  if (pendingPos_ >= pendingLen_) ++sent_;
}
