#!/bin/sh
# Builds the test for qemu_x86, afresh, and runs it in QEMU, under
# tests/broker_test/with_broker.py, from a west workspace whose ZEPHYR_BASE is
# set, with Zephyr 3.7's SDK's QEMU first in PATH for Zephyr 3.7:
#
#     with_broker.py tests/zephyr_broker_test/run.sh <build dir> [<CMake argument>...]
set -e
here=$(cd "$(dirname "$0")" && pwd)
build=$1
shift
west build -p always -b qemu_x86 -d "$build" "$here" -- "$@"
exec python3 "$here/../samples/qemu_sample.py" zephyr tests "$build/zephyr/zephyr.elf"
