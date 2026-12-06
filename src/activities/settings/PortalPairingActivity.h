#pragma once

#include <atomic>

#include "activities/Activity.h"
#include "network/http/PortalProvisioning.h"

class PortalPairingActivity final : public Activity {
 public:
  PortalPairingActivity(GfxRenderer& renderer, MappedInputManager& input)
      : Activity("PortalPairing", renderer, input) {}

  void onEnter() override;
  void onExit() override;
  void loop() override;
  void render(RenderLock&&) override;
  bool preventAutoSleep() override { return true; }
  bool blocksBackgroundServer() override { return true; }

 private:
  enum class State { Connecting, Waiting, Verifying, Done, Failed };
  enum class Operation { None, Start, Poll };

  State state = State::Connecting;
  Operation operation = Operation::None;
  std::atomic<bool> workerDone{true};
  bool cancelling = false;
  std::string base;
  std::string deviceCode;
  std::string userCode;
  std::string verificationUri;
  std::string qrUri;
  std::string stackName;
  portal::Reply reply;
  portal::Verification verification;
  uint32_t pollAt = 0;
  uint32_t expiresAt = 0;
  uint32_t periodMs = 5000;
  const char* message = nullptr;
  bool hasSync = false;

  void editUrl();
  void connectWifi();
  void launchRequest(Operation op);
  void startPairing();
  void finishRequest();
  void fail(const char* reason);
};
