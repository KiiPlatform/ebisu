# The tests are C++ (Catch2); the libraries under test are C. CXX is enabled
# here rather than in the root project() call so that consumers embedding ebisu
# are never asked for a C++ compiler.
enable_language(CXX)

find_package(Threads REQUIRED)

# Catch2 v3, its amalgamated header and source vendored here, alongside
# picojson.h and the shared test_callbacks.h. Catch is built once, for all the
# suites, and its main() apart, in catch_main.cpp, for each suite but one
# with a main() of its own. Its source isn't ebisu's: it is built without the
# warnings the suites ask for.
add_library(ebisu_catch STATIC catch_amalgamated.cpp)
target_include_directories(ebisu_catch PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_features(ebisu_catch PUBLIC cxx_std_14)
target_compile_definitions(ebisu_catch PRIVATE CATCH_AMALGAMATED_CUSTOM_MAIN)
if(MINGW)
    target_compile_options(ebisu_catch PRIVATE -Wa,-mbig-obj)
elseif(MSVC)
    target_compile_options(ebisu_catch PRIVATE /bigobj)
endif()
add_library(ebisu_catch_main OBJECT catch_main.cpp)
target_link_libraries(ebisu_catch_main PUBLIC ebisu_catch)

option(EBISU_TEST_JUNIT "Have each test suite write a JUnit report" OFF)
set(EBISU_JUNIT_DIR ${CMAKE_BINARY_DIR}/test-results/junit)
if(EBISU_TEST_JUNIT)
    # Catch does not create the directory itself.
    file(MAKE_DIRECTORY ${EBISU_JUNIT_DIR})
endif()

# Declares one CTest test per Catch2 binary.
#
# LABEL is what `ctest -L small` and `ctest -L large` select on: the small tests
# are self-contained, the large ones talk to a live Kii application, and the
# broker ones, under `ctest -L broker`, to a Mosquitto broker.
#
# WORKING_DIR matters: the khc suite opens fixtures as "./data/resp-login.txt",
# relative to the working directory. Each per-directory Makefile happened to run
# its binary from its own source directory, so this went unnoticed; running from
# the build tree instead silently drops those 238 assertions.
function(ebisu_add_test_suite name)
    cmake_parse_arguments(T "" "LABEL;WORKING_DIR" "SOURCES;LINK;INCLUDES;DEFINES" ${ARGN})

    add_executable(${name} ${T_SOURCES})
    target_compile_features(${name} PRIVATE cxx_std_14)
    # The suites were compiling with no warnings enabled at all, while the
    # libraries they exercise are built -Wall -Werror.
    #
    # Deliberately without -Werror, unlike the libraries: these translation
    # units include the vendored catch_amalgamated.hpp, and failing the build
    # on a warning from a third-party header nobody here is going to fix would
    # only teach people to turn the whole thing off.
    target_compile_options(${name} PRIVATE
        $<$<CXX_COMPILER_ID:GNU,Clang,AppleClang>:-Wall>)
    # A suite can have more sections than the 32767 COFF allows an object, as
    # mingw-w64's GCC 13 gives each of the inline functions Catch and the tests
    # make one of its own: kii's MQTT suite does. The big object format has
    # room for them.
    if(MINGW)
        target_compile_options(${name} PRIVATE -Wa,-mbig-obj)
    elseif(MSVC)
        target_compile_options(${name} PRIVATE /bigobj)
    endif()
    # Without NOMINMAX, the Windows headers some suites include, the broker's
    # and the large ones', define min and max as macros, and std::min no
    # longer compiles. Catch v2's header used to include windows.h with it
    # defined, before the suites' own includes did.
    if(WIN32)
        target_compile_definitions(${name} PRIVATE NOMINMAX)
    endif()
    target_link_libraries(${name} PRIVATE ebisu_catch_main ${T_LINK})
    if(T_INCLUDES)
        target_include_directories(${name} PRIVATE ${T_INCLUDES})
    endif()
    if(T_DEFINES)
        target_compile_definitions(${name} PRIVATE ${T_DEFINES})
    endif()

    if(NOT T_WORKING_DIR)
        message(FATAL_ERROR "ebisu_add_test_suite(${name}): WORKING_DIR is required")
    endif()

    # `ctest --output-junit` records one entry per suite, which would lose the
    # per-test-case detail the CI report is built from -- that granularity is
    # what names the individual failing assertion on a pull request. Catch's own
    # junit reporter keeps it, so use that when reporting is asked for.
    #
    # --out=, not -o followed by the path: on Windows Catch takes an argument
    # starting with '/' for an option, so under wine "-o /home/..." has no
    # file to write to.
    set(command_args "")
    if(EBISU_TEST_JUNIT)
        list(APPEND command_args -r junit --out=${EBISU_JUNIT_DIR}/${name}.xml)
    endif()

    add_test(NAME ${name}
        COMMAND ${name} ${command_args}
        WORKING_DIRECTORY ${T_WORKING_DIR})
    # Catch fails a run whose test cases were all skipped, with 4, such as a
    # suite this system can run none of: ctest says it skipped them.
    set_tests_properties(${name} PROPERTIES LABELS "${T_LABEL}" SKIP_RETURN_CODE 4)
endfunction()

# The suites call internals -- _init_mqtt_state, _handle_command, khc_state_*
# and some forty others -- which the shared libraries no longer export now that
# they are built with hidden visibility. Linking the object libraries instead
# keeps those reachable, since visibility governs the dynamic symbol table and
# not static linking.
set(EBISU_JKII_OBJS ebisu_jkii_objs ebisu_core_objs)
set(EBISU_KHC_OBJS ebisu_khc_objs ebisu_core_objs)
# ebisu_core once, though both khc and jkii link it. kii links neither khc nor
# kmqtt, but its tests and tio's send their requests through khc and connect to
# the broker with kmqtt, as most applications do: they are left out with either.
set(EBISU_KMQTT_OBJS ebisu_kmqtt_objs ebisu_core_objs)
set(EBISU_TEST_CLIENTS FALSE)
if(TARGET ebisu_khc_objs AND TARGET ebisu_kmqtt_objs)
    set(EBISU_TEST_CLIENTS TRUE)
else()
    message(STATUS "Tests of kii and tio disabled: they run over khc and kmqtt, "
        "which EBISU_KHC or EBISU_KMQTT leaves out")
endif()
set(EBISU_KII_OBJS ebisu_kii_objs ${EBISU_KHC_OBJS} ${EBISU_KMQTT_OBJS} ${EBISU_JKII_OBJS})
list(REMOVE_DUPLICATES EBISU_KII_OBJS)
set(EBISU_TIO_OBJS ebisu_tio_objs ${EBISU_KII_OBJS})

add_subdirectory(small_test)

# Checked when it builds rather than by ctest: nothing in it runs.
add_subdirectory(header_check)

# The ports, khc, kii and tio built without logging too, and a look for their
# messages in what that builds.
if(EBISU_LOG)
    add_subdirectory(no_log)
endif()

# platform's Schannel port, whose test looks for what the port logs.
if(WIN32 AND EBISU_LOG)
    add_subdirectory(schannel)
endif()

option(EBISU_BUILD_FUZZERS "Build the libFuzzer targets in tests/fuzz. Needs clang" OFF)
if(EBISU_BUILD_FUZZERS)
    add_subdirectory(fuzz)
endif()

# The large tests exercise a live backend, and test_env.h raises #error when
# APP_ID is absent, so they cannot even compile without credentials. Configure
# them only when those are present rather than breaking the default build.
set(EBISU_APP_ID "$ENV{APP_ID}" CACHE STRING "Kii application ID used by the large tests")
set(EBISU_DEFAULT_SITE "$ENV{DEFAULT_SITE}" CACHE STRING "Kii site used by the large tests")

if(EBISU_APP_ID AND EBISU_DEFAULT_SITE)
    if(EBISU_TEST_CLIENTS)
        add_subdirectory(large_test)
    endif()
else()
    message(STATUS
        "Large tests disabled: set APP_ID and DEFAULT_SITE in the environment, "
        "or -DEBISU_APP_ID=... -DEBISU_DEFAULT_SITE=..., to enable them")
endif()

# Against a broker that tests/broker_test/with_broker.py runs in a container,
# so off unless asked for: `ctest --preset all` would otherwise fail without
# one.
option(EBISU_TEST_BROKER "Build the tests against a Mosquitto broker" OFF)
if(EBISU_TEST_BROKER AND EBISU_TEST_CLIENTS)
    add_subdirectory(broker_test)
endif()
