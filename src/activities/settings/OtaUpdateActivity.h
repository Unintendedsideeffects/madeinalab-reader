#pragma once
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

#include <atomic>
#include <cstddef>
#include <vector>

#include "activities/Activity.h"
#include "network/ota/OtaUpdater.h"
#include "util/ButtonNavigator.h"

class OtaUpdateActivity : public Activity {
  enum State {
    WIFI_SELECTION,
    CHECKING_RELEASES,
    SELECTING_RELEASE,
    WAITING_CONFIRMATION,
    UPDATE_IN_PROGRESS,
    EMPTY_LIST,
    FAILED,
    FINISHED,
    SHUTTING_DOWN
  };

  // Can't initialize this to 0 or the first render doesn't happen
  static constexpr unsigned int UNINITIALIZED_PERCENTAGE = 111;

  enum class OtaWorkerCmd { NONE, LOAD_RELEASES, INSTALL_UPDATE };

  State state = WIFI_SELECTION;
  unsigned int lastUpdaterPercentage = UNINITIALIZED_PERCENTAGE;
  OtaUpdater updater;
  ButtonNavigator buttonNavigator;
  std::vector<OtaUpdater::ReleaseEntry> displayReleases;
  OtaUpdater::ReleaseEntry confirmedEntry;
  int selectedReleaseIndex = 0;
  bool displayTruncated = false;
  bool failedDuringInstall = false;
  unsigned long restartAtMs = 0;
  const char* failedDetail = nullptr;

  // Worker task for background OTA operations (created after Wi-Fi connects).
  TaskHandle_t otaWorkerTaskHandle = nullptr;
  std::atomic<bool> workerExitRequested{false};
  std::atomic<bool> workerHasExited{false};
  std::atomic<OtaWorkerCmd> workerCmd{OtaWorkerCmd::NONE};

  bool ensureWorkerTask();
  void startLoadReleases(const char* reclaimStage);
  void startInstallUpdate(const char* reclaimStage);
  void onWifiSelectionComplete(bool success);
  static void otaWorkerTrampoline(void* param);
  bool waitForRenderLockOrExit();
  void otaWorkerLoop();
  void dispatchWorker(OtaWorkerCmd cmd);

 public:
  explicit OtaUpdateActivity(GfxRenderer& renderer, MappedInputManager& mappedInput)
      : Activity("OtaUpdate", renderer, mappedInput), updater() {}
  void onEnter() override;
  void onExit() override;
  void loop() override;
  void render(RenderLock&&) override;
  bool preventAutoSleep() override { return state == CHECKING_RELEASES || state == UPDATE_IN_PROGRESS; }
  bool skipLoopDelay() override { return true; }  // Prevent power-saving mode
  bool blocksBackgroundServer() override { return true; }
};
