// Model of BackgroundWifiCoordinator::reconcile + evaluateReconcile. stop() is synchronous here.
let requested = false, started = false, attempted = false;
let running = false, retry = false, associated = false, owned = false;
let blocked = false, usb = false;
let suspended = false;   // a blocking screen stopped the service but kept Wi-Fi up

export const closeBook = () => { if (!blocked) requested = true; };
export const setBlocked = (value: boolean) => { blocked = value; };
export const setUsb = (value: boolean) => { usb = value; };
export const taskConnects = () => { if (running && !associated) associated = true; };
export const taskEnds = () => { if (running) { running = false; associated = false; owned = false; } };
// releaseRadioForReader(): the reader takes the radio and the session ends, suspended or not.
export const openBook = () => { running = false; associated = false; owned = false; requested = false; started = false; attempted = false; suspended = false; };
export const retryExpires = () => { retry = false; };

export const tick = (heapOk: boolean) => {
  if (requested) {
    if (usb && !running && !retry && !(suspended && blocked)) {
      if (suspended) associated = false;   // radio off; the on-charge server reconnects for itself
      requested = false; started = false; attempted = false; suspended = false;
    } else if (started && !running && !retry) {
      requested = false; started = false; attempted = false;
    }
  }
  if (!requested || blocked) {
    if (running) {                       // StopBgWifi, keepWifi = blocked
      if (requested && associated) { started = false; attempted = false; suspended = true; }  // not finished
      running = false;
      if (!blocked && owned) associated = false;
      owned = false;
    }
  } else if (associated) {
    if (!running && !retry) { if (heapOk) { running = true; owned = false; } else retry = true; }
  } else if (running && !attempted) {
    running = false; owned = false;
  } else if (!running && !retry) {
    if (heapOk) { running = true; owned = true; attempted = true; } else retry = true;
  }
  if (requested && running) { started = true; suspended = false; }
};
// The session's radio must have an owner once no blocking screen is up.
export const noOrphanRadio = () => !(associated && !running && !requested && !blocked && !usb);
