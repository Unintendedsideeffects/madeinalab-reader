// Model of BackgroundWifiService::stop()/spawnTask() (main loop) against run()'s cleanup (bgwifi task).
// Each action is one step another task can interleave with.
type Service = "Stopped" | "Running" | "StopRequested" | "Wedged";
let service: Service = "Stopped";
let handleSet = false;                                   // taskHandle != nullptr
let task: "none" | "running" | "handleCleared" = "none"; // run(): body, then cleanup's two stores
let main: "idle" | "waiting" = "idle";

export const spawn = () => {
  if (main !== "idle" || handleSet || service !== "Stopped" || task !== "none") return;
  service = "Running"; handleSet = true; task = "running";
};
export const stopCas = () => {
  if (main !== "idle" || !handleSet) return;
  if (service === "Running") service = "StopRequested";
  main = "waiting";
};
export const waitDone = () => { if (main === "waiting" && !handleSet) main = "idle"; };
export const timeoutCas = () => {
  if (main !== "waiting" || !handleSet) return;
  if (service === "StopRequested") service = "Wedged";
  main = "idle";
};
export const taskClearsHandle = () => {  // stop seen, linger expiry, or Wi-Fi lost
  if (task !== "running") return;
  handleSet = false; task = "handleCleared";
};
export const taskPublishesStopped = () => {
  if (task !== "handleCleared") return;
  service = "Stopped"; task = "none";
};
// Once the task is gone and nobody is mid-stop, the service must be startable again.
export const restartableWhenIdle = () => !(task === "none" && main === "idle") || service === "Stopped";
