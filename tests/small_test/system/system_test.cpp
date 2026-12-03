// The system of the POSIX port, on Windows the Win32 port's, or the FreeRTOS
// port's, in QEMU, as tests/freertos_small builds it: the tasks it runs, the
// locks it makes, and the inline calls over its operations. Its tasks run the
// cases' work, which so run where std::thread doesn't, as on FreeRTOS.
#include "catch_amalgamated.hpp"

#if defined(EBISU_TEST_SYSTEM_FREERTOS)
#include <ebisu_freertos.h>
#elif defined(_WIN32)
#include <ebisu_win32.h>
#else
#include <ebisu_posix.h>
#endif

#include <time.h>

#include <atomic>
#include <chrono>
#include <functional>
#include <vector>
#if !defined(EBISU_TEST_SYSTEM_FREERTOS)
#include <thread>
#endif

namespace {

#if defined(EBISU_TEST_SYSTEM_FREERTOS)
// Tasks of the suite's priority, so that they share the processor with it, of
// 1024 words of stack, or on ESP-IDF, whose StackType_t is a byte, 4096 bytes.
ebisu_system_t* port_system()
{
    static ebisu_freertos_system_t sys;
    static bool made = false;
    if (!made) {
#ifdef ESP_PLATFORM
        ebisu_freertos_system_init(&sys, 4096, 1);
#else
        ebisu_freertos_system_init(&sys, 1024, 1);
#endif
        made = true;
    }
    return &sys.base;
}
#elif defined(_WIN32)
ebisu_system_t* port_system()
{
    return ebisu_win32_system();
}
#else
ebisu_system_t* port_system()
{
    return ebisu_posix_system();
}
#endif

// Lets another task run: on FreeRTOS by a delay of 0, which yields there;
// elsewhere as std::this_thread::yield() does. On POSIX a delay of 0 is a
// sleep, of the timer's slack at the least: the lock case's 8000 of them, each
// with the other tasks waiting for the lock, took it past 10 seconds under
// valgrind on CI.
void yield_to_others(ebisu_system_t* sys)
{
#if defined(EBISU_TEST_SYSTEM_FREERTOS)
    ebisu_system_delay_ms(sys, 0);
#else
    (void)sys;
    std::this_thread::yield();
#endif
}

// Waits for done, by the system's delays, 10 seconds at the most: whether it
// came.
bool wait_until(ebisu_system_t* sys, const std::function<bool()>& done)
{
    const uint64_t until = ebisu_system_monotonic_ms(sys) + 10000;
    while (!done()) {
        if (ebisu_system_monotonic_ms(sys) >= until) {
            return false;
        }
        ebisu_system_delay_ms(sys, 1);
    }
    return true;
}

// Tasks of the system's, the ith of which runs work(i), and which are waited
// for to end.
class Tasks {
public:
    Tasks(ebisu_system_t* sys, int count, std::function<void(int)> work)
        : sys_(sys), work_(std::move(work)), runs_(count) {
        for (int i = 0; i < count; ++i) {
            runs_[i].tasks = this;
            runs_[i].index = i;
            if (sys_->ops->task_create(sys_, "test task", run, &runs_[i]) == EBISU_TASK_OK) {
                ++started_;
            }
        }
    }
    ~Tasks() { join(); }
    Tasks(const Tasks&) = delete;
    Tasks& operator=(const Tasks&) = delete;

    int started() const { return started_; }

    // Waits for each task started to end, for as long as they take, as
    // std::thread::join() does: a task that never ends is CTest's timeout. The
    // destructor waits so too, so that no task outlives what its work uses.
    void join() {
        while (ended_.load() != started_) {
            ebisu_system_delay_ms(sys_, 1);
        }
    }

private:
    struct Run {
        Tasks* tasks;
        int index;
    };

    static void* run(void* param) {
        Run* r = static_cast<Run*>(param);
        r->tasks->work_(r->index);
        ++r->tasks->ended_;
        return nullptr;
    }

    ebisu_system_t* sys_;
    std::function<void(int)> work_;
    std::vector<Run> runs_;
    int started_ = 0;
    std::atomic<int> ended_{0};
};

}

TEST_CASE( "The port's system runs a task with its parameter" ) {
    ebisu_system_t* sys = port_system();
    std::atomic<int> ran(-1);
    Tasks tasks(sys, 1, [&ran](int i) { ran = i; });
    REQUIRE( tasks.started() == 1 );
    tasks.join();
    CHECK( ran.load() == 0 );
}

TEST_CASE( "The port's system makes a lock that lets one task hold it at a time" ) {
    ebisu_system_t* sys = port_system();
    ebisu_lock_t* lock = ebisu_system_lock_create(sys);
    REQUIRE( lock != nullptr );
    std::atomic<int> inside(0);
    std::atomic<bool> overlapped(false);
    long counter = 0;
    {
        Tasks tasks(sys, 4, [&](int) {
            for (int i = 0; i < 2000; ++i) {
                ebisu_lock_acquire(lock);
                if (++inside > 1) {
                    overlapped = true;
                }
                long value = counter;
                // May let another task run, which the lock keeps out.
                yield_to_others(sys);
                counter = value + 1;
                --inside;
                ebisu_lock_release(lock);
            }
        });
        REQUIRE( tasks.started() == 4 );
        tasks.join();
    }
    CHECK_FALSE( overlapped );
    CHECK( counter == 8000 );
    ebisu_system_lock_destroy(sys, lock);
}

TEST_CASE( "Each lock the port's system makes is a lock of its own" ) {
    ebisu_system_t* sys = port_system();
    ebisu_lock_t* a = ebisu_system_lock_create(sys);
    ebisu_lock_t* b = ebisu_system_lock_create(sys);
    REQUIRE( a != nullptr );
    REQUIRE( b != nullptr );
    CHECK( a != b );
    ebisu_lock_acquire(a);
    // Another task takes b while a is held, and waits for a.
    std::atomic<bool> took_b(false);
    std::atomic<bool> took_a(false);
    {
        Tasks other(sys, 1, [&](int) {
            ebisu_lock_acquire(b);
            took_b = true;
            ebisu_lock_acquire(a);
            took_a = true;
            ebisu_lock_release(a);
            ebisu_lock_release(b);
        });
        REQUIRE( other.started() == 1 );
        CHECK( wait_until(sys, [&took_b] { return took_b.load(); }) );
        ebisu_system_delay_ms(sys, 100);
        CHECK_FALSE( took_a );
        ebisu_lock_release(a);
        other.join();
    }
    CHECK( took_a );
    ebisu_system_lock_destroy(sys, b);
    ebisu_system_lock_destroy(sys, a);
}

TEST_CASE( "The port's system makes and destroys many locks, leaving nothing behind" ) {
    // valgrind and ASan's leak check see any left.
    ebisu_system_t* sys = port_system();
    std::vector<ebisu_lock_t*> locks;
    for (int i = 0; i < 1000; ++i) {
        ebisu_lock_t* lock = ebisu_system_lock_create(sys);
        REQUIRE( lock != nullptr );
        locks.push_back(lock);
    }
    for (ebisu_lock_t* lock : locks) {
        ebisu_lock_acquire(lock);
        ebisu_lock_release(lock);
        ebisu_system_lock_destroy(sys, lock);
    }
}

#if !defined(EBISU_TEST_SYSTEM_FREERTOS)
// The port's clock, and the steady clock just before and just after it.
struct clock_reading_t {
    std::chrono::steady_clock::time_point before;
    uint64_t ms;
    std::chrono::steady_clock::time_point after;
};

static clock_reading_t read_clocks(ebisu_system_t* sys)
{
    clock_reading_t r;
    r.before = std::chrono::steady_clock::now();
    r.ms = ebisu_system_monotonic_ms(sys);
    r.after = std::chrono::steady_clock::now();
    return r;
}

// Whole milliseconds from one time to another, which comes after it.
static uint64_t ms_between(std::chrono::steady_clock::time_point from,
        std::chrono::steady_clock::time_point to)
{
    return (uint64_t)std::chrono::duration_cast<std::chrono::milliseconds>(
            to - from).count();
}

TEST_CASE( "The port's system delays and keeps time through the inline calls" ) {
    ebisu_system_t* sys = port_system();
    // GetTickCount64() counts in steps of 10 to 16 ms. Under wine it is the
    // time wineserver last wrote down: every 16 ms while it runs, falling
    // behind while it doesn't, as on a busy machine. So the port's clock is
    // first read as it moves on, when it says what time it is, but for a
    // step: then, within the 5 ms between the readings either side of it.
    const auto start_by = std::chrono::steady_clock::now() + std::chrono::seconds(5);
    clock_reading_t last = read_clocks(sys);
    clock_reading_t start = read_clocks(sys);
    while ((start.ms == last.ms ||
                start.after - last.before >= std::chrono::milliseconds(5)) &&
            start.after < start_by) {
        last = start;
        start = read_clocks(sys);
    }
    REQUIRE( start.ms != last.ms );

    const auto delayed = std::chrono::steady_clock::now();
    ebisu_system_delay_ms(sys, 100);
    CHECK( std::chrono::steady_clock::now() - delayed >= std::chrono::milliseconds(100) );

    // Then it has moved as far as the steady clock, but for a step: under
    // wine, once it has caught up.
    const auto end_by = std::chrono::steady_clock::now() + std::chrono::seconds(5);
    clock_reading_t end = read_clocks(sys);
    while (end.ms - start.ms + 20 < ms_between(start.after, end.before) &&
            end.after < end_by) {
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
        end = read_clocks(sys);
    }
    INFO( "the port's clock moved " << end.ms - start.ms << " ms in " <<
            ms_between(start.after, end.before) << " to " <<
            ms_between(start.after, end.after) << " ms" );
    CHECK( end.ms - start.ms + 20 >= ms_between(start.after, end.before) );
    // And no further: start.ms was the time, but for a step, within 5 ms of
    // start.after.
    CHECK( end.ms - start.ms <= ms_between(start.after, end.after) + 25 );
}

#if !defined(_WIN32) && defined(CLOCK_BOOTTIME)
// The monotonic clock has to keep counting while the device sleeps. Linux's
// CLOCK_MONOTONIC stops while the system is suspended, and its CLOCK_BOOTTIME
// doesn't. On a system that was never suspended the two agree, so this tells
// them apart only after a suspend.
TEST_CASE( "The POSIX system's monotonic clock counts the time the system was suspended" ) {
    struct timespec ts;
    REQUIRE( clock_gettime(CLOCK_BOOTTIME, &ts) == 0 );
    const uint64_t boot_ms = (uint64_t)ts.tv_sec * 1000 + (uint64_t)ts.tv_nsec / 1000000;
    const uint64_t ms = ebisu_system_monotonic_ms(port_system());
    CHECK( ms >= boot_ms );
    CHECK( ms - boot_ms < 1000 );
}
#endif

TEST_CASE( "The port's system gives the time of day as its clock, the same one each time" ) {
    ebisu_system_t* sys = port_system();
    ebisu_clock_t* clock = ebisu_system_clock(sys);
    REQUIRE( clock != nullptr );
    CHECK( ebisu_system_clock(sys) == clock );

    auto seconds = [] {
        return (int64_t)std::chrono::duration_cast<std::chrono::seconds>(
                std::chrono::system_clock::now().time_since_epoch()).count();
    };
    const int64_t before = seconds();
    int64_t now = 0;
    CHECK( ebisu_clock_get_time(clock, &now) );
    const int64_t after = seconds();
    // Read a little apart, and maybe rounded otherwise.
    CHECK( now >= before - 1 );
    CHECK( now <= after + 1 );

    // The system keeps the time: none from servers, and nothing to doubt.
    CHECK( clock->ops->stated == nullptr );
    CHECK( clock->ops->doubt == nullptr );
    ebisu_clock_forget_time(clock);
    CHECK( ebisu_clock_get_time(clock, &now) );
}
#endif

// Never shorter than asked, by a monotonic clock, as ebisu_system.h has it: the
// steady clock, or where there is none of the host's to read, as on FreeRTOS in
// QEMU, the system's own.
TEST_CASE( "The port's system delays at least as long as asked, short delays too" ) {
    ebisu_system_t* sys = port_system();
    // Below a clock tick of Windows, of 1 to 15.6 ms, about one, and past it.
    for (uint32_t ms : { 1u, 2u, 3u, 5u, 10u, 15u, 16u, 17u, 31u, 33u }) {
        INFO( ms );
#if defined(EBISU_TEST_SYSTEM_FREERTOS)
        const uint64_t start = ebisu_system_monotonic_ms(sys);
        ebisu_system_delay_ms(sys, ms);
        CHECK( ebisu_system_monotonic_ms(sys) - start >= ms );
#else
        const auto start = std::chrono::steady_clock::now();
        ebisu_system_delay_ms(sys, ms);
        CHECK( std::chrono::steady_clock::now() - start >= std::chrono::milliseconds(ms) );
#endif
    }
    // No wait at all, which ends.
    ebisu_system_delay_ms(sys, 0);
}
