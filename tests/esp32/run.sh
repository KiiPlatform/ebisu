#!/bin/bash
# Builds one of the tests' firmwares here with ESP-IDF, as export.sh sets it up
# in the environment, and runs it in Espressif's QEMU, exiting with its
# status. A test's directory has its sdkconfig.defaults, and a configuration of
# it is either another file of its, sdkconfig.<name>, on top of them, in a
# build of its own, or, without such a file, the CMake variable
# EBISU_TEST_CONFIG, such as the suite to build, in the test's one build, which
# then builds again only what the configuration changes. Its run_test.args,
# if it has one, are run_test.py's arguments for it, such as the environment
# variables it is given. A test with a helper/ directory has a program of
# its own there, a CMake project for this machine, whose executable, helper,
# run_test.py runs alongside the firmware.
#
# Usage: run.sh <test> [<configuration>]
# For instance: run.sh freertos hz100, or run.sh small khc
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd)
test=$1
config=${2:-}
project=$here/$test
defaults=$project/sdkconfig.defaults
cmake_config=()
if [ -n "$config" ] && [ -f "$project/sdkconfig.$config" ]; then
    build=$here/../../build/esp32-$test-$config
    defaults="$defaults;$project/sdkconfig.$config"
else
    build=$here/../../build/esp32-$test
    if [ -n "$config" ]; then
        cmake_config=(-D "EBISU_TEST_CONFIG=$config")
    fi
fi
mkdir -p "$(dirname "$build")"
idf.py -C "$project" -B "$build" -D SDKCONFIG="$build/sdkconfig" \
    -D SDKCONFIG_DEFAULTS="$defaults" "${cmake_config[@]}" build > "$build.log" 2>&1 ||
    { tail -40 "$build.log"; exit 1; }
# The flash image of the size the build is for.
flash_size=$(sed -n 's/^CONFIG_ESPTOOLPY_FLASHSIZE="\(.*\)"$/\1/p' "$build/sdkconfig")
(cd "$build" && python -m esptool --chip esp32 merge_bin --fill-flash-size "$flash_size" \
    -o flash.bin @flash_args > /dev/null)
args=()
if [ -f "$project/run_test.args" ]; then
    read -r -a args < "$project/run_test.args"
fi
if [ -f "$project/helper/CMakeLists.txt" ]; then
    { cmake -S "$project/helper" -B "$build-helper" -G Ninja &&
        cmake --build "$build-helper"; } > "$build-helper.log" 2>&1 ||
        { tail -40 "$build-helper.log"; exit 1; }
    args+=(--helper "$build-helper/helper")
fi
python "$here/run_test.py" "${args[@]}" "$build/flash.bin"
