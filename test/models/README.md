# Background Wi-Fi State Models

Exhaustive state-space models checked with [`tla`](https://www.npmjs.com/package/tla) to check
concurrency and lifecycle invariants for background Wi-Fi.

These models cover the design, not the C++ implementation directly. Whenever `BackgroundWifiService::stop()`, task
cleanup in `BackgroundWifiService::run()`, or `BackgroundWifiCoordinator::reconcile()` / `releaseRadioForReader()`
changes, update the matching model here.

## Models

### `stop-handshake.tla.ts`

- **Models**: Single-core interleaving between the main loop (`spawnTask()`, `stop()`, and its stop-timeout path) and
  the `bgwifi` FreeRTOS task's final cleanup stores (`taskHandle = nullptr` followed by `serviceState.store(Stopped)`).
- **Mirrors**: `src/network/background/BackgroundWifiService.h`, `src/network/background/BackgroundWifiService.cpp`, and
  `background_server::transitionServiceState` / `requestStop` / `noteStopTimeout` in
  `src/network/background/BackgroundServerPolicy.cpp`.
- **Invariant**: `restartableWhenIdle` — once the task is gone and the main loop is no longer mid-stop, `serviceState`
  is always `Stopped` (never stuck in `StopRequested` or `Wedged`).
- **Leaves out**: Wi-Fi association, HTTP request handling, mutex ownership diagnostics, heap checks, retry backoff, and
  the 30 s wall-clock deadline duration.

### `session.tla.ts`

- **Models**: Coordinator session lifecycle across book close/open, blocking activities (`blocksBackgroundServer()`), USB
  power changes, deferred heap retries, and session suspension/resumption.
- **Mirrors**: `src/network/background/BackgroundWifiCoordinator.cpp` (`reconcile()`, `applyReconcileDecision()`,
  `releaseRadioForReader()`, `endSession()`) and `evaluateSessionEnd()` / `evaluateReconcile()` /
  `shouldSuspendSessionOnStop()` / `sessionRemainsSuspended()` in
  `src/network/background/BackgroundServerPolicy.cpp`.
- **Invariant**: `noOrphanRadio` — when no blocking screen is active and USB is disconnected, the STA radio is never
  left associated without an active session or running `bgwifi` task.
- **Leaves out**: Asynchronous `stop()` interleavings (covered by `stop-handshake.tla.ts`), `usbBackgroundServerRunning`
  hand-off when the on-charge server is already running, credential lookup and stale-latch recovery, timed-sleep
  refreshes, and deep sleep preparation.

## Running

Requires only Node 22+ (no Java install needed).

```bash
cd test/models
npm ci --ignore-scripts
npm run check
```

To check a single model:

```bash
cd test/models
npx tla stop-handshake.tla.ts -noTE -deadlock
npx tla session.tla.ts -noTE -deadlock
```
