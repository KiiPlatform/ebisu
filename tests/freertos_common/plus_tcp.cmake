# FreeRTOS-Plus-TCP for the tests' firmware: the release a test names, checked
# against its hash, which ebisu_test_freertos_plus_tcp(<version> [<option>...])
# declares as freertos_plus_tcp, for the caller to make available with
# FetchContent, after the kernel. The options are FetchContent_Declare()'s, as
# SOURCE_SUBDIR not-built, for a caller that builds the sources itself.

# ebisu_fetch_declare(), which downloads with retries.
include(${CMAKE_CURRENT_LIST_DIR}/../../cmake/EbisuFetch.cmake)

# The releases, checked against their hashes: FreeRTOS LTS 202406's, and the
# latest.
set(ebisu_plus_tcp_sha256_V4.2.6 76190ec494c584104bec69fcfa7b17868cb3691fff2e133bf18eed557e7a6145)
set(ebisu_plus_tcp_sha256_V4.4.2 bea95f97c6eecfc957e3fba411a21055ef9f26906b3268bee911a7d2756bf181)

macro(ebisu_test_freertos_plus_tcp version)
    if(NOT DEFINED ebisu_plus_tcp_sha256_${version})
        message(FATAL_ERROR "No such FreeRTOS-Plus-TCP to test with: ${version}")
    endif()
    include(FetchContent)
    ebisu_fetch_declare(freertos_plus_tcp
        URL https://github.com/FreeRTOS/FreeRTOS-Plus-TCP/releases/download/${version}/FreeRTOS-Plus-TCP-${version}.zip
        URL_HASH SHA256=${ebisu_plus_tcp_sha256_${version}}
        DOWNLOAD_EXTRACT_TIMESTAMP TRUE
        ${ARGN})
endmacro()
