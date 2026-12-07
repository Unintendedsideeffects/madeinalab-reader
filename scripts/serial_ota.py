#!/usr/bin/env python3
"""Flash a reader over USB CDC. Requires pyserial."""

import argparse
import base64
import hashlib
from pathlib import Path
import struct
import sys
import time
import zlib

import serial

LEGACY_CHUNK = 1024
MAX_FRAME = 16 * 1024
ERROR_PREFIXES = (b"OTA_ERR:", b"OTA_FAST_ERR:")


def write(port, data):
    if port.write(data) != len(data):
        raise OSError("Short serial write")


def reply(port, prefixes, seconds=15):
    deadline = time.monotonic() + seconds
    # Keep partial lines across readline() timeouts. Debug lines can precede
    # an acknowledgement, especially with legacy firmware.
    line = bytearray()
    while time.monotonic() < deadline:
        part = port.readline()
        line.extend(part)
        if not part.endswith(b"\n"):
            continue
        result = bytes(line).strip()
        line.clear()
        if result.startswith(ERROR_PREFIXES):
            raise RuntimeError(result.decode("ascii", "replace"))
        if result.startswith(prefixes):
            return result
    raise TimeoutError("Reader did not acknowledge the command")


def command(port, payload, expected, seconds=15):
    write(port, b"CMD:" + payload + b"\n")
    return reply(port, expected, seconds)


def wait_until_ready(port):
    for _ in range(25):
        try:
            if command(port, b"PING", (b"PONG",), 3) == b"PONG":
                return
        except TimeoutError:
            pass
    raise TimeoutError("Reader did not respond to PING after opening the port")


def report(sent, total, start):
    elapsed = time.monotonic() - start
    print(f"{sent:,}/{total:,} bytes in {elapsed:.2f} s ({sent / max(elapsed, 0.001) / 1000:.1f} kB/s)", flush=True)


def legacy(port, image):
    if command(port, b"OTA_BEGIN", (b"OTA_OK",)) != b"OTA_OK":
        raise RuntimeError("Unexpected OTA_BEGIN response")
    start = time.monotonic()
    try:
        for i in range(0, len(image), LEGACY_CHUNK):
            chunk = image[i:i + LEGACY_CHUNK]
            if command(port, b"OTA_DATA:" + base64.b64encode(chunk), (b"OTA_OK",), 25) != b"OTA_OK":
                raise RuntimeError("Unexpected OTA_DATA response")
            if i and i % (256 * LEGACY_CHUNK) == 0:
                report(i + len(chunk), len(image), start)
        if command(port, b"OTA_END", (b"OTA_OK",), 60) != b"OTA_OK":
            raise RuntimeError("Unexpected OTA_END response")
    except (OSError, RuntimeError, KeyboardInterrupt):
        try:
            command(port, b"OTA_ABORT", (b"OTA_OK",), 3)
        except (OSError, RuntimeError):
            pass
        raise
    report(len(image), len(image), start)
    print("Device accepted the image using legacy verification.", flush=True)


def binary(port, image, digest, frame_size, abort_after):
    frame_count = (len(image) + frame_size - 1) // frame_size
    if abort_after is not None and not 0 < abort_after < frame_count:
        raise ValueError("--abort-after must precede the final frame")
    request = f"OTA_FAST:{len(image)}:{digest}".encode()
    start = time.monotonic()
    ready = command(port, request, (b"OTA_FAST_READY:",), 75)
    if int(ready.split(b":", 1)[1]) != frame_size:
        raise RuntimeError("Reader changed the frame size after negotiation")

    for frame_index, offset in enumerate(range(0, len(image), frame_size), 1):
        payload = image[offset:offset + frame_size]
        write(port, struct.pack("<II", len(payload), zlib.crc32(payload)) + payload)
        sent = offset + len(payload)
        if sent == len(image):
            result = reply(port, (b"OTA_FAST_STATS:", b"OTA_FAST_DONE:"), 60)
            if result.startswith(b"OTA_FAST_STATS:"):
                print(result.decode("ascii"), flush=True)
                result = reply(port, (b"OTA_FAST_DONE:",), 5)
            if result != f"OTA_FAST_DONE:{digest}".encode():
                raise RuntimeError("Device checksum differs from the uploaded image")
            report(sent, len(image), start)
            print(f"Verified SHA-256 {digest}", flush=True)
            return
        ack = reply(port, (b"OTA_FAST_ACK:",))
        if ack != f"OTA_FAST_ACK:{sent}".encode():
            raise RuntimeError("Device acknowledgement does not match the sent length")
        if frame_index % 64 == 0:
            report(sent, len(image), start)
        if abort_after == frame_index:
            write(port, bytes(8))
            try:
                reply(port, (b"OTA_FAST_DONE:",))
            except RuntimeError as exc:
                if str(exc) != "OTA_FAST_ERR:aborted":
                    raise
            else:
                raise RuntimeError("The device did not acknowledge the abort")
            print(f"Device aborted after {sent:,} bytes. The boot partition was not changed.", flush=True)
            return


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("firmware", type=Path)
    parser.add_argument("--port", default="/dev/ttyACM0")
    parser.add_argument("--legacy", action="store_true", help="use the original text protocol")
    parser.add_argument("--abort-after", type=int, metavar="FRAMES", help="exercise a binary abort at a frame boundary")
    args = parser.parse_args()
    image = args.firmware.read_bytes()
    if not image or image[0] != 0xE9:
        parser.error("firmware is not an ESP application image")
    digest = hashlib.sha256(image).hexdigest()
    port = serial.Serial()
    port.port, port.baudrate, port.timeout, port.write_timeout = args.port, 115200, 0.25, 10
    port.dtr = port.rts = False
    try:
        with port:
            wait_until_ready(port)
            caps = b""
            if not args.legacy:
                try:
                    caps = command(port, b"OTA_CAPS", (b"OTA_CAPS:",), 8)
                except TimeoutError:
                    pass
            if caps.startswith(b"OTA_CAPS:binary-v1:"):
                frame_size = int(caps.rsplit(b":", 1)[1])
                if not 4096 <= frame_size <= MAX_FRAME or frame_size % 4096:
                    raise RuntimeError("Unsupported device frame size")
                print(f"Binary serial OTA ({frame_size:,} bytes per frame)", flush=True)
                binary(port, image, digest, frame_size, args.abort_after)
            else:
                if args.abort_after is not None:
                    raise ValueError("--abort-after requires binary serial OTA support")
                print("Legacy serial OTA", flush=True)
                legacy(port, image)
    except (OSError, RuntimeError, ValueError, KeyboardInterrupt) as exc:
        print(f"Serial OTA stopped: {exc or 'interrupted'}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
