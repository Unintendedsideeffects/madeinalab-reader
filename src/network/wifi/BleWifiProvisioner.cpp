#include "network/wifi/BleWifiProvisioner.h"

#if ENABLE_BLE_WIFI_PROVISIONING

#include <Logging.h>
#include <NimBLEDevice.h>
#include <NimBLEServer.h>

#include "network/wifi/BleCredentialParser.h"

namespace {
constexpr const char* kServiceUuid = "41cb0001-b8f4-4e4a-9f49-ecb9d6fd4b90";
constexpr const char* kCharacteristicUuid = "41cb0002-b8f4-4e4a-9f49-ecb9d6fd4b90";
}  // namespace

class BleWifiProvisioner::ServerDisconnectCallbacks : public NimBLEServerCallbacks {
 public:
  explicit ServerDisconnectCallbacks(const BleWifiProvisioner* owner) : owner(owner) {}

  void onDisconnect(NimBLEServer* pServer, NimBLEConnInfo& connInfo, int reason) override {
    (void)pServer;
    (void)connInfo;
    (void)reason;
    // stop() clears running before tearing the stack down; the phone's disconnect often lands during that
    // teardown, and restarting advertising then races deinit().
    if (!owner || !owner->running.load()) {
      return;
    }
    NimBLEDevice::startAdvertising();
    LOG_DBG("BLE", "Client disconnected — restarted advertising");
  }

 private:
  const BleWifiProvisioner* owner;
};

class BleWifiProvisioner::CredentialCharacteristicCallbacks : public NimBLECharacteristicCallbacks {
 public:
  explicit CredentialCharacteristicCallbacks(BleWifiProvisioner* owner) : owner(owner) {}

  void onWrite(NimBLECharacteristic* characteristic, NimBLEConnInfo& connInfo) override {
    (void)connInfo;
    if (!owner || !characteristic) {
      return;
    }

    std::string payload = characteristic->getValue();
    owner->handleIncomingPayload(payload);
  }

 private:
  BleWifiProvisioner* owner;
};

BleWifiProvisioner::BleWifiProvisioner() : stateMutex(xSemaphoreCreateMutex()) {
  if (!stateMutex) {
    LOG_ERR("BLE", "Failed to create state mutex - BLE Wifi Provisioner init failed");
  }
}

BleWifiProvisioner::~BleWifiProvisioner() {
  stop();
  if (stateMutex) {
    vSemaphoreDelete(stateMutex);
    stateMutex = nullptr;
  }
}

bool BleWifiProvisioner::start(const std::string& deviceName) {
  if (running.load()) {
    return true;
  }
  if (!stateMutex) {
    return false;
  }

  xSemaphoreTake(stateMutex, portMAX_DELAY);
  credentialsReady = false;
  pendingSsid.clear();
  pendingPassword.clear();
  statusMessage = "Starting BLE...";
  xSemaphoreGive(stateMutex);

  NimBLEDevice::init(deviceName.c_str());
  server = NimBLEDevice::createServer();
  if (!server) {
    setStatusMessage("BLE server create failed");
    releaseStack();
    return false;
  }

  serverCallbacks = new (std::nothrow) ServerDisconnectCallbacks(this);
  if (!serverCallbacks) {
    setStatusMessage("OOM: BLE server callbacks");
    releaseStack();
    return false;
  }
  // We own serverCallbacks and free it in releaseStack(). NimBLE's default (deleteCallbacks=true) would also
  // delete it from ~NimBLEServer during deinit(true): a double free that trips multi_heap_free on teardown.
  server->setCallbacks(serverCallbacks, false);

  service = server->createService(kServiceUuid);
  if (!service) {
    setStatusMessage("BLE service create failed");
    releaseStack();
    return false;
  }

  characteristic = service->createCharacteristic(kCharacteristicUuid, NIMBLE_PROPERTY::READ | NIMBLE_PROPERTY::WRITE);
  if (!characteristic) {
    setStatusMessage("BLE characteristic create failed");
    releaseStack();
    return false;
  }

  callbacks = new (std::nothrow) CredentialCharacteristicCallbacks(this);
  if (!callbacks) {
    setStatusMessage("OOM: BLE characteristic callbacks");
    releaseStack();
    return false;
  }
  characteristic->setCallbacks(callbacks);
  characteristic->setValue("Send WiFi credentials payload");

  service->start();
  NimBLEAdvertising* advertising = NimBLEDevice::getAdvertising();
  advertising->addServiceUUID(kServiceUuid);
  advertising->enableScanResponse(true);
  NimBLEDevice::startAdvertising();

  running.store(true);
  setStatusMessage("BLE ready: write SSID/password");
  LOG_DBG("BLE", "WiFi provisioning BLE started");
  return true;
}

void BleWifiProvisioner::releaseStack() {
  // deinit(true) deletes the server, service and characteristic, which still point at our callback objects,
  // so tear the stack down first and free the callbacks (owned by us, see start()) afterwards.
  NimBLEDevice::deinit(true);
  server = nullptr;
  service = nullptr;
  characteristic = nullptr;
  delete callbacks;
  callbacks = nullptr;
  delete serverCallbacks;
  serverCallbacks = nullptr;
}

void BleWifiProvisioner::stop() {
  if (!running.exchange(false)) {
    return;
  }

  NimBLEDevice::stopAdvertising();
  releaseStack();
  setStatusMessage("BLE stopped");
  LOG_DBG("BLE", "WiFi provisioning BLE stopped");
}

bool BleWifiProvisioner::takeCredentials(std::string& ssidOut, std::string& passwordOut) {
  if (!stateMutex) {
    return false;
  }

  xSemaphoreTake(stateMutex, portMAX_DELAY);
  if (!credentialsReady) {
    xSemaphoreGive(stateMutex);
    return false;
  }

  ssidOut = pendingSsid;
  passwordOut = pendingPassword;
  credentialsReady = false;
  pendingSsid.clear();
  pendingPassword.clear();
  xSemaphoreGive(stateMutex);
  return true;
}

std::string BleWifiProvisioner::getStatusMessage() const {
  if (!stateMutex) {
    return "BLE unavailable";
  }

  xSemaphoreTake(stateMutex, portMAX_DELAY);
  std::string message = statusMessage;
  xSemaphoreGive(stateMutex);
  return message;
}

void BleWifiProvisioner::handleIncomingPayload(const std::string& payload) {
  if (!stateMutex) {
    LOG_ERR("BLE", "State mutex is null, handleIncomingPayload aborted");
    return;
  }
  std::string ssid;
  std::string password;
  if (!ble_credential_parser::parse(payload, ssid, password)) {
    setStatusMessage("Invalid payload");
    return;
  }

  xSemaphoreTake(stateMutex, portMAX_DELAY);
  pendingSsid = ssid;
  pendingPassword = password;
  credentialsReady = true;
  statusMessage = "Credentials received";
  xSemaphoreGive(stateMutex);

  LOG_DBG("BLE", "Received WiFi credentials over BLE for SSID: %s", ssid.c_str());
}

void BleWifiProvisioner::setStatusMessage(const std::string& message) {
  if (!stateMutex) {
    return;
  }

  xSemaphoreTake(stateMutex, portMAX_DELAY);
  statusMessage = message;
  xSemaphoreGive(stateMutex);
}

#endif
