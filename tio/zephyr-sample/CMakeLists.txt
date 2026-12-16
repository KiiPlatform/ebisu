# The Zephyr sample, a Zephyr application. ebisu is the Zephyr module of this
# checkout, two directories up: see ../../zephyr/module.yml.
cmake_minimum_required(VERSION 3.20.0)

get_filename_component(ebisu_root ${CMAKE_CURRENT_LIST_DIR}/../.. ABSOLUTE)
list(APPEND ZEPHYR_EXTRA_MODULES ${ebisu_root})

find_package(Zephyr REQUIRED HINTS $ENV{ZEPHYR_BASE})
project(ebisu_zephyr_sample)

target_sources(app PRIVATE src/main.c)

# The CA certificates, the FreeRTOS sample's, those Kii Cloud's certificates
# chain to: see ../freertos-sample/ca.pem. As the bytes of an array, which
# src/main.c ends with a NUL.
set(gen_dir ${ZEPHYR_BINARY_DIR}/include/generated)
generate_inc_file_for_target(app ${ebisu_root}/tio/freertos-sample/ca.pem ${gen_dir}/ca.pem.inc)
