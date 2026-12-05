#!/usr/bin/env python3
"""Run a PlatformIO Unity test image in Espressif's QEMU fork and report the verdict.

The image must have been built first, without running it:

    pio test -e qemu --without-testing --without-uploading -f test_chrono
    python tools/qemu_test.py --log test_chrono.log

QEMU (https://github.com/espressif/qemu/releases, qemu-system-xtensa) emulates the
ESP32 CPU, flash, UART and timers, but not WiFi: the 'qemu' environment simulates the
link (WIFI_SIMULATION) and the firmware reaches its mock MQTT broker over loopback.

Exit codes: 0 all tests passed, 1 a test failed or the firmware crashed,
2 timeout without a Unity summary, 3 setup problem (missing file, QEMU not started).
"""

import argparse
import os
import re
import socket
import subprocess
import sys
import time
from pathlib import Path

FLASH_SIZE = 4 * 1024 * 1024
# Flash layout of an ESP32 (not S2/S3/C3) Arduino image
OFFSETS = {"bootloader.bin": 0x1000, "partitions.bin": 0x8000, "firmware.bin": 0x10000}

UNITY_SUMMARY = re.compile(r"(\d+) Tests (\d+) Failures (\d+) Ignored")
CRASH_MARKERS = ("Guru Meditation Error", "abort() was called", "Backtrace:")


def make_flash_image(build_dir: Path, target: Path) -> None:
    """Merge bootloader, partition table and application into a raw flash image."""
    image = bytearray(b"\xff" * FLASH_SIZE)
    for name, offset in OFFSETS.items():
        data = (build_dir / name).read_bytes()
        image[offset : offset + len(data)] = data
    target.write_bytes(image)


def free_port() -> int:
    with socket.socket() as sock:
        sock.bind(("127.0.0.1", 0))
        return sock.getsockname()[1]


def connect(port: int, qemu: subprocess.Popen, timeout: float) -> socket.socket | None:
    deadline = time.monotonic() + timeout
    while time.monotonic() < deadline and qemu.poll() is None:
        try:
            return socket.create_connection(("127.0.0.1", port), timeout=1)
        except OSError:
            time.sleep(0.1)
    return None


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--env", default="qemu", help="PlatformIO environment (default: qemu)")
    parser.add_argument(
        "--qemu",
        default=os.environ.get("QEMU_ESP32", "qemu-system-xtensa"),
        help="qemu-system-xtensa executable (default: $QEMU_ESP32 or the one in PATH)",
    )
    parser.add_argument("--timeout", type=float, default=120, help="seconds to wait for the Unity summary")
    parser.add_argument("--log", type=Path, help="write the serial output to this file")
    args = parser.parse_args()

    build_dir = Path(".pio") / "build" / args.env
    missing = [name for name in OFFSETS if not (build_dir / name).is_file()]
    if missing:
        print(f"Missing in {build_dir}: {', '.join(missing)}. Build the test image first.", file=sys.stderr)
        return 3

    flash = build_dir / "qemu_flash.bin"
    make_flash_image(build_dir, flash)

    port = free_port()
    command = [
        args.qemu,
        "-machine", "esp32",
        "-display", "none",
        "-monitor", "none",
        "-drive", f"file={flash},if=mtd,format=raw",
        # The emulated timer watchdog fires spuriously when the host is slow
        "-global", "driver=timer.esp32.timg,property=wdt_disable,value=true",
        # QEMU waits for our connection before starting, so no output is lost
        "-serial", f"tcp:127.0.0.1:{port},server=on,wait=on",
    ]
    try:
        qemu = subprocess.Popen(command, stdin=subprocess.DEVNULL)
    except OSError as exc:
        print(f"Cannot start {args.qemu}: {exc}", file=sys.stderr)
        return 3

    text = ""
    verdict = 2
    try:
        serial = connect(port, qemu, timeout=20)
        if serial is None:
            print("QEMU did not open its serial port", file=sys.stderr)
            return 3
        serial.settimeout(1)
        deadline = time.monotonic() + args.timeout
        while time.monotonic() < deadline:
            try:
                data = serial.recv(4096)
            except socket.timeout:
                continue
            if not data:  # QEMU exited
                break
            chunk = data.decode("utf-8", errors="replace")
            sys.stdout.write(chunk)
            sys.stdout.flush()
            text += chunk
            summary = UNITY_SUMMARY.search(text)
            if summary:
                tests, failures, ignored = (int(group) for group in summary.groups())
                verdict = 0 if tests > 0 and failures == 0 and ignored == 0 else 1
                break
            if any(marker in text for marker in CRASH_MARKERS):
                verdict = 1
                break
        serial.close()
    finally:
        qemu.kill()
        qemu.wait()
        if args.log:
            args.log.write_text(text, encoding="utf-8")

    print()
    print({0: "QEMU TEST PASSED", 1: "QEMU TEST FAILED", 2: f"QEMU TEST TIMEOUT after {args.timeout:.0f} s"}[verdict])
    return verdict


if __name__ == "__main__":
    sys.exit(main())
