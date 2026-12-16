# The Zephyr port's MQTT client, ebisu_zephyr_mqtt_t, against the broker tests'
# Mosquitto broker: a Zephyr application for qemu_x86, built and run under
# ../broker_test/with_broker.py, which says in the environment where the
# broker is and who the user is, and run in QEMU by ../samples/qemu_sample.py's
# tests, as run.sh does both. The build takes them as it configures: build it
# afresh, with `west build -p always`, under each broker. ebisu is the Zephyr
# module of this checkout, two directories up: see ../../zephyr/module.yml.
cmake_minimum_required(VERSION 3.20.0)

get_filename_component(ebisu_root ${CMAKE_CURRENT_LIST_DIR}/../.. ABSOLUTE)
list(APPEND ZEPHYR_EXTRA_MODULES ${ebisu_root})

find_package(Zephyr REQUIRED HINTS $ENV{ZEPHYR_BASE})
project(ebisu_zephyr_broker_test)

target_sources(app PRIVATE src/main.c)

foreach(name PORT PLAIN_PORT USERNAME PASSWORD CA PIN)
    if("$ENV{EBISU_BROKER_${name}}" STREQUAL "")
        message(FATAL_ERROR "No EBISU_BROKER_${name}: build under tests/broker_test/with_broker.py")
    endif()
endforeach()
foreach(name PORT PLAIN_PORT)
    if(NOT "$ENV{EBISU_BROKER_${name}}" MATCHES "^[0-9]+$")
        message(FATAL_ERROR "EBISU_BROKER_${name} is no port")
    endif()
endforeach()
if(NOT "$ENV{EBISU_BROKER_PIN}" MATCHES "^[0-9a-fA-F]+$")
    message(FATAL_ERROR "EBISU_BROKER_PIN is no SHA-256 in hex")
endif()
string(LENGTH "$ENV{EBISU_BROKER_PIN}" pin_length)
if(NOT pin_length EQUAL 64)
    message(FATAL_ERROR "EBISU_BROKER_PIN is no SHA-256 in hex")
endif()
# When the test is built, a time the broker's certificate, made just before,
# is valid at.
string(TIMESTAMP build_time "%s" UTC)
# The pin's bytes, as an initializer.
string(REGEX REPLACE "(..)" "0x\\1, " broker_pin "$ENV{EBISU_BROKER_PIN}")

# The broker's ports, TLS's and plain TCP's, the user's name and password, the pin and the build's
# time, in a header of the build tree, not on a command line: CI's logs are public. As C strings.
set(gen_dir ${ZEPHYR_BINARY_DIR}/include/generated)
foreach(name USERNAME PASSWORD)
    string(REPLACE "\\" "\\\\" value "$ENV{EBISU_BROKER_${name}}")
    string(REPLACE "\"" "\\\"" value "${value}")
    set(broker_${name} "${value}")
endforeach()
file(WRITE ${gen_dir}/broker_test_config.h
    "#define BROKER_PORT $ENV{EBISU_BROKER_PORT}\n"
    "#define BROKER_PLAIN_PORT $ENV{EBISU_BROKER_PLAIN_PORT}\n"
    "#define BROKER_USERNAME \"${broker_USERNAME}\"\n"
    "#define BROKER_PASSWORD \"${broker_PASSWORD}\"\n"
    "#define BROKER_PIN { ${broker_pin}}\n"
    "#define BUILD_TIME ${build_time}\n")

# The CA the broker's certificate is issued by, the run's own, and one it
# isn't, the Zephyr sample's, which src/main.c each ends with a NUL.
generate_inc_file_for_target(app $ENV{EBISU_BROKER_CA} ${gen_dir}/broker_ca.pem.inc)
generate_inc_file_for_target(app ${ebisu_root}/tio/freertos-sample/ca.pem ${gen_dir}/other_ca.pem.inc)
