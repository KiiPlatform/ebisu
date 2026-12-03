# tls_test_helper, for this machine, which makes the suite's TLS servers for
# the firmware: see tests/small_test/tls_over_socket/tls_test_helper.cpp.
# tests/esp32/run.sh builds it, and runs it alongside the firmware, as helper.
cmake_minimum_required(VERSION 3.16)
project(tls_test_helper CXX)
find_package(OpenSSL REQUIRED)
find_package(Threads REQUIRED)
set(suite ${CMAKE_CURRENT_LIST_DIR}/../../../small_test/tls_over_socket)
add_executable(helper ${suite}/tls_test_helper.cpp ${suite}/tls_test_server.cpp)
target_link_libraries(helper OpenSSL::SSL OpenSSL::Crypto Threads::Threads)
