# ebisu_fetch_declare(<name> URL <url> URL_HASH SHA256=<hash> [<option>...])
#
# FetchContent_Declare() for an archive, that downloads it first and tries
# again when the download fails. CMake's own download tries again only when it
# can't connect, or times out, not when the server answers with an error, as
# GitHub's release downloads have at times, failing a CI job for it. The other
# options are FetchContent_Declare()'s.
#
# The archive is kept in the directory EBISU_DOWNLOADS names in the
# environment, if it does, as tests/mbedtls/install_mbedtls.sh keeps its own,
# for builds to share and CI to cache, or else in the build tree's _downloads.
# It is checked against its hash, and not downloaded again while it matches;
# FetchContent then takes it from there.

include_guard(GLOBAL)
include(FetchContent)

function(ebisu_fetch_declare name)
    cmake_parse_arguments(PARSE_ARGV 1 arg "" "URL;URL_HASH" "")
    if(NOT arg_URL OR NOT arg_URL_HASH MATCHES "^SHA256=([0-9a-fA-F]+)$")
        message(FATAL_ERROR "ebisu_fetch_declare(${name}): needs URL and URL_HASH SHA256=<hash>")
    endif()
    string(TOLOWER ${CMAKE_MATCH_1} hash)
    get_filename_component(file_name ${arg_URL} NAME)
    if(DEFINED ENV{EBISU_DOWNLOADS} AND NOT "$ENV{EBISU_DOWNLOADS}" STREQUAL "")
        set(dir $ENV{EBISU_DOWNLOADS})
    else()
        set(dir ${CMAKE_BINARY_DIR}/_downloads)
    endif()
    set(file ${dir}/${name}-${file_name})

    if(EXISTS ${file})
        file(SHA256 ${file} have)
        if(NOT have STREQUAL hash)
            file(REMOVE ${file})
        endif()
    endif()
    # Five tries, 10, 20, 30 and 40 seconds apart. A download that stalls for a
    # minute fails, to be tried again.
    set(tries 5)
    foreach(try RANGE 1 ${tries})
        if(EXISTS ${file})
            break()
        endif()
        file(DOWNLOAD ${arg_URL} ${file}.part
            STATUS status TLS_VERIFY ON INACTIVITY_TIMEOUT 60)
        list(GET status 0 code)
        list(GET status 1 why)
        string(REPLACE "\"" "" why "${why}")
        if(code EQUAL 0)
            file(SHA256 ${file}.part have)
            if(have STREQUAL hash)
                file(RENAME ${file}.part ${file})
                break()
            endif()
            set(why "SHA-256 ${have}, not ${hash}")
        endif()
        file(REMOVE ${file}.part)
        if(try EQUAL tries)
            message(FATAL_ERROR "Downloading ${arg_URL} failed ${tries} times, the last: ${why}")
        endif()
        math(EXPR wait "${try} * 10")
        message(STATUS "Downloading ${arg_URL} failed (${why}): trying again in ${wait} s")
        execute_process(COMMAND ${CMAKE_COMMAND} -E sleep ${wait})
    endforeach()

    FetchContent_Declare(${name}
        URL ${file}
        URL_HASH SHA256=${hash}
        ${arg_UNPARSED_ARGUMENTS})
endfunction()
