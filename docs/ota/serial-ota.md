# Serial firmware updates

Build a reader application image and connect the reader over USB. Open the serial port from one tool at a time. Opening it can reset the reader.

```sh
uv run --with pyserial python scripts/serial_ota.py firmware.bin --port /dev/ttyACM0
```

The uploader probes for binary support and uses the legacy text protocol when the reader does not advertise it. Pass `--legacy` to select the text protocol explicitly. For a recovery test, `--abort-after 2` sends two binary frames and requests cancellation before the final frame.

## Binary protocol v1

The host sends `CMD:OTA_CAPS\n`. The reader advertises `OTA_CAPS:binary-v1:16384`. The host then sends `CMD:OTA_FAST:<size>:<sha256>\n`, where the size is the number of application image bytes and the digest is lowercase hex. It waits for `OTA_FAST_READY:16384` while the reader erases the required inactive partition region in one operation.

Each frame starts with two little-endian 32-bit integers, payload length and IEEE CRC-32, followed by the payload. Every frame is 16 KiB except the final frame, which contains exactly the remaining bytes. The reader responds with `OTA_FAST_ACK:<cumulative bytes>` after validating each non-final frame. Wait for that acknowledgement before sending another frame. The reader can write the validated frame while the next frame arrives. The final checksum confirmation means the complete image was written and selected for boot. An eight-byte zero header at a frame boundary requests cancellation.

The reader checks the full image SHA-256 and validates the ESP application image before selecting its partition. It sends `OTA_FAST_DONE:<sha256>` and reboots. The preceding `OTA_FAST_STATS` line reports partition preparation time and cumulative frame receive and flash write time in microseconds. The uploader reports elapsed transfer time and throughput.

The binary receiver suspends the normal application loop and turns off Wi-Fi during upload. It checks heap headroom before allocating a 16 KiB frame and a USB RX queue large enough for one complete frame. A disconnect, ten seconds without progress, invalid frame, incorrect digest, or explicit cancellation aborts the upload and keeps the current boot partition. If the host is interrupted in the middle of a frame, let the device time out before reconnecting.

## Legacy measurements

On a reader with the profiling command, `CMD:OTA_PROFILE` toggles diagnostic lines following legacy data acknowledgements. Each line contains the time since the previous reply, receive time from the first available byte through the complete line, base64 decode time, flash write time, and reply enqueue time. All values are in microseconds. Keep profiling off during normal legacy uploads.
