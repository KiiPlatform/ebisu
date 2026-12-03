#!/usr/bin/env python3
"""Runs a test firmware for ESP-IDF in Espressif's QEMU and exits with its
status.

  run_test.py <flash image> [<seconds>]

The image is the build merged into a flash image, as esptool's merge_bin
makes it. The firmware ends with a line "ebisu-test-exit: <status>", as
tests/esp32/common/board_esp32.c writes it, as nothing in Espressif's QEMU
lets the firmware exit it: this stops QEMU there, and exits with the status.
A crash, as ESP-IDF reports one, or no such line within the seconds, 300 by
default, fails. The console is printed as it comes."""

import re
import subprocess
import sys
import threading

CRASH = re.compile(r"Guru Meditation|abort\(\) was called|stack overflow|assert failed")
EXIT = re.compile(r"^ebisu-test-exit: (\d+)")


def main(argv):
    if len(argv) not in (2, 3):
        print(__doc__, file=sys.stderr)
        return 2
    image = argv[1]
    seconds = float(argv[2]) if len(argv) == 3 else 300.0
    qemu = subprocess.Popen(
        ["qemu-system-xtensa", "-nographic", "-machine", "esp32", "-m", "4M",
         "-drive", f"file={image},if=mtd,format=raw", "-nic", "user,model=open_eth"],
        stdin=subprocess.DEVNULL, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    timer = threading.Timer(seconds, qemu.kill)
    timer.start()
    status = None
    try:
        for raw in qemu.stdout:
            line = raw.decode("utf-8", "replace").rstrip("\r\n")
            print(line, flush=True)
            match = EXIT.match(line)
            if match:
                status = int(match.group(1))
                break
            if CRASH.search(line):
                print("run_test: the firmware crashed", flush=True)
                status = 1
                break
    finally:
        timer.cancel()
        qemu.kill()
        qemu.wait()
    if status is None:
        print(f"run_test: no exit line within {seconds:g} seconds", flush=True)
        return 1
    return status


if __name__ == "__main__":
    sys.exit(main(sys.argv))
