#!/bin/bash
# Builds one of the tests' firmwares here with ESP-IDF, as export.sh sets it up
# in the environment, and runs it in Espressif's QEMU, exiting with its
# status. A test's directory has its sdkconfig.defaults, and a configuration of
# it is another file of its, sdkconfig.<name>, on top of them.
#
# Usage: run.sh <test> [<configuration>]
# For instance: run.sh freertos hz100
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd)
test=$1
config=${2:-}
project=$here/$test
build=$here/../../build/esp32-$test${config:+-$config}
defaults=$project/sdkconfig.defaults${config:+;$project/sdkconfig.$config}
mkdir -p "$(dirname "$build")"
idf.py -C "$project" -B "$build" -D SDKCONFIG="$build/sdkconfig" \
    -D SDKCONFIG_DEFAULTS="$defaults" build > "$build.log" 2>&1 ||
    { tail -40 "$build.log"; exit 1; }
(cd "$build" && python -m esptool --chip esp32 merge_bin --fill-flash-size 4MB \
    -o flash.bin @flash_args > /dev/null)
python "$here/run_test.py" "$build/flash.bin" 300
