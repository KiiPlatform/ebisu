#ifndef EBISU_LTEST_PLATFORM_H
#define EBISU_LTEST_PLATFORM_H

// What the large tests take from the platform they run on, in one place: the
// threads the tasks they test run on, with the mutexes and condition variables
// the tests and those tasks share; sleeping; and the clocks. The tests use
// these, never the standard library's threads and clocks themselves. On a host
// they are the standard library's. On a board, with EBISU_LTEST_BOARD, they are
// its ltest_board.h's, as tests/freertos_large has them. The socket, with TLS,
// is the platform's of ebisu_platform_socket.h, with the TLS configuration of
// secure_socket_impl.h's platform_tls().

#ifdef EBISU_LTEST_BOARD
#include "ltest_board.h"
#else

#include <stdint.h>

#include <chrono>
#include <condition_variable>
#include <mutex>
#include <thread>

namespace ebisu {
namespace ltest {

// A thread, started with a function and its argument, which is joined, or
// moved; a mutex; and a condition variable, waited on with a
// std::unique_lock of the mutex.
typedef std::thread thread;
typedef std::mutex mutex;
typedef std::condition_variable condition_variable;

// Sleeps for at least the duration.
template <class Rep, class Period>
inline void sleep_for(const std::chrono::duration<Rep, Period>& duration)
{
    std::this_thread::sleep_for(duration);
}

// The monotonic clock, in milliseconds.
inline uint64_t steady_ms()
{
    return (uint64_t)std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now().time_since_epoch()).count();
}

// The time of day, in microseconds since the epoch.
inline int64_t wall_us()
{
    return (int64_t)std::chrono::duration_cast<std::chrono::microseconds>(
            std::chrono::system_clock::now().time_since_epoch()).count();
}

}
}

#endif /* EBISU_LTEST_BOARD */

#endif /* EBISU_LTEST_PLATFORM_H */
