#ifndef EBISU_LTEST_BOARD_H
#define EBISU_LTEST_BOARD_H

// What the large tests take from the platform, as ltest_platform.h has it, on
// ESP-IDF: threads, mutexes and condition variables the C++ library's, over
// ESP-IDF's pthreads, each thread of CONFIG_PTHREAD_TASK_STACK_SIZE_DEFAULT
// bytes; sleeping the C++ library's; the monotonic clock esp_timer's; and the
// time of day the C library's, which large_main.cpp sets to the host's, as
// tests/esp32/run_test.py gives it, nothing in QEMU having it.

#include <stdint.h>

#include <chrono>
#include <condition_variable>
#include <mutex>
#include <thread>

#include <esp_timer.h>

#include <ebisu_platform_socket.h>

extern "C" ebisu_logger_t* sample_logger(void);

namespace ebisu {
namespace ltest {

// Sets the TLS configuration up, from the options, with the CA certificates
// of the FreeRTOS sample's ca.pem: see large_main.cpp.
bool board_tls_init(ebisu_platform_tls_t* tls, ebisu_tls_options_t* options);

// The sockets' logger: the ESP32 sample's, to ESP-IDF's log.
inline ebisu_logger_t* board_logger()
{
    return sample_logger();
}

typedef std::thread thread;
typedef std::mutex mutex;
typedef std::condition_variable condition_variable;

template <class Rep, class Period>
inline void sleep_for(const std::chrono::duration<Rep, Period>& duration)
{
    std::this_thread::sleep_for(duration);
}

inline uint64_t steady_ms()
{
    return (uint64_t)esp_timer_get_time() / 1000;
}

inline int64_t wall_us()
{
    return (int64_t)std::chrono::duration_cast<std::chrono::microseconds>(
            std::chrono::system_clock::now().time_since_epoch()).count();
}

}
}

#endif /* EBISU_LTEST_BOARD_H */
