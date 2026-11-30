// The tests' own threads, locks, sleeps and steady clock, for the servers and
// peers they run: the C++ library's, or on FreeRTOS, as
// tests/freertos_socket_contract builds the suites, FreeRTOS's tasks, mutexes,
// delays and the kernel's ticks, as newlib's C++ library has neither
// std::thread nor std::mutex, and a steady clock only of semihosting's
// seconds.
#ifndef EBISU_TEST_TASKS_H
#define EBISU_TEST_TASKS_H

#include <ebisu_object.h>
#include <ebisu_system.h>

#include <chrono>
#include <functional>
#include <utility>

#if defined(EBISU_TEST_FREERTOS)
#include <FreeRTOS.h>
#include <semphr.h>
#include <task.h>
#else
#include <mutex>
#include <thread>
#endif

namespace test_tasks {

#if defined(EBISU_TEST_FREERTOS)
// A task that runs what it is given, as std::thread runs it: joined, or the
// program aborts.
class thread {
public:
    thread() {}
    template <class F>
    explicit thread(F f) : state_(new state()) {
        state_->work = std::function<void()>(std::move(f));
        state_->done = xSemaphoreCreateBinary();
        // Of the suite's priority, and room for the peers' buffers of 16 KB.
        if (state_->done == nullptr ||
                xTaskCreate(run, "test", 8192, state_, 1, nullptr) != pdPASS) {
            configASSERT(false);
        }
    }
    thread(thread&& other) : state_(other.state_) { other.state_ = nullptr; }
    thread& operator=(thread&& other) {
        configASSERT(state_ == nullptr);
        state_ = other.state_;
        other.state_ = nullptr;
        return *this;
    }
    thread(const thread&) = delete;
    thread& operator=(const thread&) = delete;
    ~thread() { configASSERT(state_ == nullptr); }

    bool joinable() const { return state_ != nullptr; }
    void join() {
        xSemaphoreTake(state_->done, portMAX_DELAY);
        vSemaphoreDelete(state_->done);
        delete state_;
        state_ = nullptr;
    }

private:
    struct state {
        std::function<void()> work;
        SemaphoreHandle_t done = nullptr;
    };
    static void run(void* param) {
        state* s = static_cast<state*>(param);
        s->work();
        xSemaphoreGive(s->done);
        vTaskDelete(nullptr);
    }
    state* state_ = nullptr;
};

class mutex {
public:
    mutex() : handle_(xSemaphoreCreateMutex()) { configASSERT(handle_ != nullptr); }
    ~mutex() { vSemaphoreDelete(handle_); }
    mutex(const mutex&) = delete;
    mutex& operator=(const mutex&) = delete;
    void lock() { xSemaphoreTake(handle_, portMAX_DELAY); }
    void unlock() { xSemaphoreGive(handle_); }

private:
    SemaphoreHandle_t handle_;
};

// The kernel's ticks, in milliseconds.
struct steady_clock {
    typedef std::chrono::milliseconds duration;
    typedef duration::rep rep;
    typedef duration::period period;
    typedef std::chrono::time_point<steady_clock> time_point;
    static const bool is_steady = true;
    static time_point now() {
        return time_point(duration((rep)xTaskGetTickCount() * (rep)portTICK_PERIOD_MS));
    }
};

inline void sleep_ms(unsigned int ms)
{
    vTaskDelay(pdMS_TO_TICKS(ms) > 0 ? pdMS_TO_TICKS(ms) : 1);
}

// Lets another task of the same priority run.
inline void yield()
{
    taskYIELD();
}
#else
typedef std::thread thread;
typedef std::mutex mutex;
typedef std::chrono::steady_clock steady_clock;

inline void sleep_ms(unsigned int ms)
{
    std::this_thread::sleep_for(std::chrono::milliseconds(ms));
}

inline void yield()
{
    std::this_thread::yield();
}
#endif

// Milliseconds since start, by the steady clock.
inline long elapsed_ms(steady_clock::time_point start)
{
    return (long)std::chrono::duration_cast<std::chrono::milliseconds>(
            steady_clock::now() - start).count();
}

// Holds a mutex for as long as it lives.
template <class M>
class lock_guard {
public:
    explicit lock_guard(M& m) : m_(m) { m_.lock(); }
    ~lock_guard() { m_.unlock(); }
    lock_guard(const lock_guard&) = delete;
    lock_guard& operator=(const lock_guard&) = delete;

private:
    M& m_;
};

// An ebisu_lock_t of the test's own, over a mutex, as an application has one
// of its system's.
struct ebisu_lock {
    ebisu_lock_t base;
    mutex m;

    ebisu_lock() : base{ ops() } {}
    ebisu_lock(const ebisu_lock&) = delete;
    ebisu_lock& operator=(const ebisu_lock&) = delete;

private:
    static void acquire(ebisu_lock_t* self) { EBISU_CONTAINER_OF(self, ebisu_lock, base)->m.lock(); }
    static void release(ebisu_lock_t* self) { EBISU_CONTAINER_OF(self, ebisu_lock, base)->m.unlock(); }
    static const ebisu_lock_ops_t* ops() {
        static const ebisu_lock_ops_t o = { acquire, release };
        return &o;
    }
};

} // namespace test_tasks

#endif // EBISU_TEST_TASKS_H
