#include "network/background/BackgroundServerPolicy.h"

namespace background_server {

bool canStart(const ServiceState state) { return state == ServiceState::Stopped; }

ServiceState requestStop(const ServiceState state) {
  return state == ServiceState::Running ? ServiceState::StopRequested : state;
}

ServiceState noteStopTimeout(const ServiceState state) {
  return state == ServiceState::StopRequested ? ServiceState::Wedged : state;
}

ServiceState noteCleanupComplete(const ServiceState) { return ServiceState::Stopped; }

ServiceState transitionServiceState(std::atomic<ServiceState>& state, ServiceState (*transition)(ServiceState)) {
  ServiceState current = state.load(std::memory_order_acquire);
  for (;;) {
    const ServiceState next = transition(current);
    if (next == current) {
      return current;
    }
    if (state.compare_exchange_weak(current, next, std::memory_order_acq_rel, std::memory_order_acquire)) {
      return next;
    }
  }
}

uint32_t startMinFreeBytes(const uint32_t taskStackBytes) {
  return taskStackBytes + SERVER_STARTUP_BYTES + SERVER_SAFETY_FLOOR_BYTES + START_HEADROOM_BYTES;
}

uint32_t runningMinFreeBytes() { return SERVER_SAFETY_FLOOR_BYTES + RUNNING_HEADROOM_BYTES; }

uint32_t runningAbortFreeBytes() { return OBSERVED_RUNNING_MIN_FREE_BYTES; }

RunningHeapAction evaluateRunningHeap(const uint32_t freeBytes) {
  if (freeBytes < runningAbortFreeBytes()) {
    return RunningHeapAction::StopKeepWifi;
  }
  return RunningHeapAction::KeepServing;
}

StartResourceVerdict evaluateStartResources(const StartResourceInput& input) {
  if (input.freeBytes < startMinFreeBytes(input.taskStackBytes)) {
    return StartResourceVerdict::InsufficientFree;
  }
  // Checked second so the free-heap shortfall — the one a caller can act on by
  // releasing a cache — is reported in preference to the fragmentation one.
  if (input.largestContiguousBytes < input.taskStackBytes) {
    return StartResourceVerdict::InsufficientContiguous;
  }
  return StartResourceVerdict::Ok;
}

AutoConnectDecision evaluateAutoConnect(const AutoConnectInput& input) {
  AutoConnectDecision decision;

  if (!input.connectWanted) {
    return decision;
  }
  if (input.waitingForNewCredential) {
    // The latch records a conclusion ("there is no usable credential") that can
    // be re-derived, so it must be re-checked rather than trusted. A credential
    // for the last network being present again means the latch is stale.
    if (input.hasCredentialForLastSsid && !input.lastConnectedSsid.empty()) {
      decision.action = AutoConnectAction::ClearStaleCredentialLatchAndStart;
      return decision;
    }
    decision.action = AutoConnectAction::BlockedWaitingForCredential;
    return decision;
  }
  if (input.lastConnectedSsid.empty()) {
    decision.action = AutoConnectAction::NoLastSsid;
    return decision;
  }
  if (!input.hasCredentialForLastSsid) {
    decision.action = AutoConnectAction::MissingCredentialForLastSsid;
    return decision;
  }

  decision.action = AutoConnectAction::StartWithLastCredential;
  return decision;
}

ReconcileDecision evaluateReconcile(const ReconcileInput& input) {
  ReconcileDecision decision;

  if (input.usbBackgroundServerRunning) {
    return decision;
  }

  if (!input.sessionWanted || input.blockedByActivity) {
    if (input.bgWifiRunning) {
      decision.action = ReconcileAction::StopBgWifi;
      decision.stopKeepWifi = input.blockedByActivity;
      decision.suspendSession =
          shouldSuspendSessionOnStop(input.sessionWanted, input.blockedByActivity, input.staConnected);
    }
    return decision;
  }

  if (input.staConnected) {
    if (!input.bgWifiPendingOrRunning) {
      decision.action = ReconcileAction::StartUsingCurrentConnection;
    }
    return decision;
  }

  const bool autoConnectInFlight = input.bgWifiRunning && input.wifiAutoConnectAttempted;
  if (!autoConnectInFlight && input.bgWifiRunning) {
    decision.action = ReconcileAction::StopBgWifi;
    decision.stopKeepWifi = true;
    return decision;
  }

  if (!input.bgWifiPendingOrRunning) {
    decision.action = ReconcileAction::AttemptAutoConnect;
  }

  return decision;
}

SessionEndAction evaluateSessionEnd(const SessionEndInput& input) {
  if (!input.sessionRequested || input.bgWifiPendingOrRunning) {
    return SessionEndAction::Keep;
  }
  if (input.usbPowered && !(input.sessionSuspended && input.blockedByActivity)) {
    if (input.sessionSuspended && !input.usbBackgroundServerRunning) {
      return SessionEndAction::EndForUsbAndPowerDownRadio;
    }
    return SessionEndAction::EndForUsb;
  }
  if (input.sessionStarted) {
    return SessionEndAction::EndForBgWifiStopped;
  }
  return SessionEndAction::Keep;
}

bool shouldSuspendSessionOnStop(const bool sessionRequested, const bool blockedByActivity, const bool staConnected) {
  return sessionRequested && blockedByActivity && staConnected;
}

FailedStartOutcome classifyFailedStart(const bool startRetryArmed) {
  return startRetryArmed ? FailedStartOutcome::AwaitRetry : FailedStartOutcome::EndSession;
}

bool sessionHasStarted(const bool sessionRequested, const bool bgWifiRunning) {
  return sessionRequested && bgWifiRunning;
}

bool sessionRemainsSuspended(const bool sessionSuspended, const bool sessionRequested, const bool bgWifiRunning) {
  return sessionSuspended && !sessionHasStarted(sessionRequested, bgWifiRunning);
}

bool shouldRunOnChargeBackgroundServer(const OnChargeServerInput& input) {
  return input.hasBackgroundServerCapability && input.smartEnabled && input.usbConnected && !input.blockedByActivity &&
         !input.bgWifiRunning;
}

}  // namespace background_server
