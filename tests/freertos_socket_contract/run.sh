#!/bin/sh
# Builds what every socket does, and what every system's name servers do, on
# FreeRTOS-Plus-TCP, as firmware for QEMU's Cortex-M3 board, and runs them, with
# CTest's JUnit report in test-results/junit, as CI does.
#
# Usage: tests/freertos_socket_contract/run.sh <kernel> <FreeRTOS-Plus-TCP> [ipv6]
# For instance: tests/freertos_socket_contract/run.sh V11.1.0 V4.2.6
set -eu
root=$(cd "$(dirname "$0")/../.." && pwd)
kernel=$1
tcp=$2
ipv6=OFF
name="$kernel-$tcp"
if [ "${3:-}" = ipv6 ]; then
    ipv6=ON
    name="$name-ipv6"
fi
build="$root/build/freertos_socket_contract-$name"
cmake -S "$root/tests/freertos_socket_contract" -B "$build" \
    -D EBISU_TEST_KERNEL="$kernel" -D EBISU_TEST_PLUS_TCP="$tcp" -D EBISU_TEST_IPV6="$ipv6"
cmake --build "$build" -j "$(nproc)"
mkdir -p "$root/test-results/junit"
# Verbose, for each suite's lines in the log, whether or not it passes.
ctest --test-dir "$build" --verbose \
    --output-junit "$root/test-results/junit/freertos_socket_contract-$name.xml"
