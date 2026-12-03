#!/usr/bin/env python3
"""Runs a test firmware for ESP-IDF in Espressif's QEMU and exits with its
status.

  run_test.py [--seconds <s>] [--env <NAME>]... [--helper <program>] <flash image>

The image is the build merged into a flash image, as esptool's merge_bin
makes it. The firmware ends with a line "ebisu-test-exit: <status>", as
tests/esp32/common/board_esp32.c writes it, as nothing in Espressif's QEMU
lets the firmware exit it: this stops QEMU there, and exits with the status.
A crash, as ESP-IDF reports one, or no such line within the seconds, 300 by
default, fails. The console is printed as it comes.

A firmware that asks for input with a line "ebisu-test-input:", as
tests/esp32/common/test_input.c does, is given NAME=value lines on the
console's input, ended by an empty one: TIME, the host's time of day in
seconds, and each --env variable this has in its environment, which may be a
secret, and is never printed.

A --helper program runs alongside the firmware, for it to connect to, until
the firmware ends: it starts with a line "port <n>", the port it listens at
on this machine's loopback, which the firmware is given in the input as
EBISU_TEST_HELPER=10.0.2.2:<n>, the address QEMU's network gives this
machine's loopback."""

import argparse
import os
import re
import subprocess
import sys
import threading
import time

CRASH = re.compile(r"Guru Meditation|abort\(\) was called|stack overflow|assert failed")
EXIT = re.compile(r"^ebisu-test-exit: (\d+)")
INPUT = "ebisu-test-input:"
# This machine's loopback, as QEMU's user network gives it to the firmware.
HOST = "10.0.2.2"


def start_helper(program):
    """The helper, running, and its line of the input."""
    helper = subprocess.Popen([program], stdout=subprocess.PIPE)
    words = helper.stdout.readline().decode("utf-8", "replace").split()
    if len(words) != 2 or words[0] != "port":
        helper.kill()
        helper.wait()
        sys.exit(f"run_test: {program} gave no port")
    return helper, f"EBISU_TEST_HELPER={HOST}:{words[1]}"


def main():
    parser = argparse.ArgumentParser(description=__doc__,
                                     formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--seconds", type=float, default=300.0)
    parser.add_argument("--env", action="append", default=[])
    parser.add_argument("--helper")
    parser.add_argument("image")
    args = parser.parse_args()
    helper, helper_input = start_helper(args.helper) if args.helper else (None, None)
    qemu = subprocess.Popen(
        ["qemu-system-xtensa", "-nographic", "-machine", "esp32", "-m", "4M",
         "-drive", f"file={args.image},if=mtd,format=raw", "-nic", "user,model=open_eth"],
        stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    timer = threading.Timer(args.seconds, qemu.kill)
    timer.start()
    status = None
    try:
        for raw in qemu.stdout:
            line = raw.decode("utf-8", "replace").rstrip("\r\n")
            print(line, flush=True)
            if line == INPUT:
                given = [f"TIME={int(time.time())}"]
                if helper_input:
                    given.append(helper_input)
                given += [f"{name}={os.environ[name]}" for name in args.env
                          if name in os.environ]
                qemu.stdin.write(("\n".join(given) + "\n\n").encode())
                qemu.stdin.flush()
                continue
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
        if helper:
            helper.kill()
            helper.wait()
    if status is None:
        print(f"run_test: no exit line within {args.seconds:g} seconds", flush=True)
        return 1
    return status


if __name__ == "__main__":
    sys.exit(main())
