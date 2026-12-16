/* The system, its locks and its logger on Zephyr. */

#include "ebisu_zephyr.h"

#include <ebisu_object.h>

#include <stdint.h>
#include <stdio.h>

#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/sys/slist.h>

LOG_MODULE_REGISTER(ebisu, CONFIG_EBISU_LOG_LEVEL);

#if defined(CONFIG_DYNAMIC_THREAD)

/* A task: its thread, its stack, and what it runs, from the heap, until the
   system frees them once the thread is gone. */
typedef struct task_t {
    struct k_thread thread;
    k_thread_stack_t* stack;
    EBISU_TASK_ENTRY entry;
    void* param;
    ebisu_zephyr_system_t* system;
    sys_snode_t node;
} task_t;

static void task_main(void* p1, void* p2, void* p3)
{
    task_t* task = (task_t*)p1;
    ebisu_zephyr_system_t* system = task->system;
    k_spinlock_key_t key;
    (void)p2;
    (void)p3;
    (void)task->entry(task->param);
    /* For the system to free once the thread is gone, which it isn't while it
       runs this. */
    key = k_spin_lock(&system->_ended_lock);
    sys_slist_append(&system->_ended, &task->node);
    k_spin_unlock(&system->_ended_lock, key);
}

/* Frees the tasks that ended whose threads are gone. */
static void free_ended(ebisu_zephyr_system_t* system)
{
    for (;;) {
        task_t* gone = NULL;
        sys_snode_t* node;
        sys_snode_t* prev = NULL;
        k_spinlock_key_t key = k_spin_lock(&system->_ended_lock);
        SYS_SLIST_FOR_EACH_NODE(&system->_ended, node) {
            task_t* task = CONTAINER_OF(node, task_t, node);
            if (k_thread_join(&task->thread, K_NO_WAIT) == 0) {
                sys_slist_remove(&system->_ended, prev, node);
                gone = task;
                break;
            }
            prev = node;
        }
        k_spin_unlock(&system->_ended_lock, key);
        if (gone == NULL) {
            return;
        }
        (void)k_thread_stack_free(gone->stack);
        k_free(gone);
    }
}

static ebisu_task_code_t task_create(
        ebisu_system_t* self,
        const char* name,
        EBISU_TASK_ENTRY entry,
        void* entry_param)
{
    ebisu_zephyr_system_t* system = EBISU_CONTAINER_OF(self, ebisu_zephyr_system_t, base);
    task_t* task;
    k_tid_t tid;
    free_ended(system);
    task = (task_t*)k_malloc(sizeof(*task));
    if (task == NULL) {
        return EBISU_TASK_FAIL;
    }
    task->stack = k_thread_stack_alloc(system->_stack_size, 0);
    if (task->stack == NULL) {
        k_free(task);
        return EBISU_TASK_FAIL;
    }
    task->entry = entry;
    task->param = entry_param;
    task->system = system;
    tid = k_thread_create(&task->thread, task->stack, system->_stack_size, task_main, task,
            NULL, NULL, system->_priority, 0, K_FOREVER);
    if (name != NULL) {
        (void)k_thread_name_set(tid, name);
    }
    k_thread_start(tid);
    return EBISU_TASK_OK;
}

#endif /* CONFIG_DYNAMIC_THREAD */

static void delay_ms(ebisu_system_t* self, uint32_t msec)
{
    uint32_t left = msec;
    (void)self;
    if (msec == 0) {
        k_yield();
        return;
    }
    /* k_msleep() takes an int32_t, and returns what was left of one that
       k_wakeup() ended. */
    while (left > 0) {
        int32_t turn = left > (uint32_t)INT32_MAX ? INT32_MAX : (int32_t)left;
        int32_t rest = k_msleep(turn);
        left -= (uint32_t)(turn - (rest > 0 ? rest : 0));
    }
}

static uint64_t monotonic_ms(ebisu_system_t* self)
{
    (void)self;
    return (uint64_t)k_uptime_get();
}

static ebisu_lock_t* lock_create(ebisu_system_t* self);
static void lock_destroy(ebisu_system_t* self, ebisu_lock_t* lock);

/* The clock the application set: Zephyr keeps no time of day of its own. */
static ebisu_clock_t* system_clock(ebisu_system_t* self)
{
    return EBISU_CONTAINER_OF(self, ebisu_zephyr_system_t, base)->_clock;
}

static const ebisu_system_ops_t system_ops = {
#if defined(CONFIG_DYNAMIC_THREAD)
    task_create,
#else
    NULL,
#endif
    delay_ms,
    monotonic_ms,
    lock_create,
    lock_destroy,
    system_clock
};

void ebisu_zephyr_system_init(ebisu_zephyr_system_t* system, size_t stack_size, int priority)
{
    system->base.ops = &system_ops;
    system->_stack_size = stack_size;
    system->_priority = priority;
    system->_clock = NULL;
    sys_slist_init(&system->_ended);
}

void ebisu_zephyr_system_set_clock(ebisu_zephyr_system_t* system, ebisu_clock_t* clock)
{
    system->_clock = clock;
}

static void lock(ebisu_lock_t* self)
{
    ebisu_zephyr_lock_t* lock = EBISU_CONTAINER_OF(self, ebisu_zephyr_lock_t, base);
    (void)k_mutex_lock(&lock->_mutex, K_FOREVER);
}

static void unlock(ebisu_lock_t* self)
{
    ebisu_zephyr_lock_t* lock = EBISU_CONTAINER_OF(self, ebisu_zephyr_lock_t, base);
    (void)k_mutex_unlock(&lock->_mutex);
}

static const ebisu_lock_ops_t lock_ops = {
    lock,
    unlock
};

bool ebisu_zephyr_lock_init(ebisu_zephyr_lock_t* lock)
{
    lock->base.ops = &lock_ops;
    return k_mutex_init(&lock->_mutex) == 0;
}

void ebisu_zephyr_lock_destroy(ebisu_zephyr_lock_t* lock)
{
    (void)lock;
}

/* An ebisu_zephyr_lock_t of its own, from the kernel's heap. */
static ebisu_lock_t* lock_create(ebisu_system_t* self)
{
    ebisu_zephyr_lock_t* lock = (ebisu_zephyr_lock_t*)k_malloc(sizeof(*lock));
    (void)self;
    if (lock == NULL) {
        return NULL;
    }
    if (!ebisu_zephyr_lock_init(lock)) {
        k_free(lock);
        return NULL;
    }
    return &lock->base;
}

static void lock_destroy(ebisu_system_t* self, ebisu_lock_t* lock)
{
    ebisu_zephyr_lock_t* zephyr_lock = EBISU_CONTAINER_OF(lock, ebisu_zephyr_lock_t, base);
    (void)self;
    ebisu_zephyr_lock_destroy(zephyr_lock);
    k_free(zephyr_lock);
}

/* Formatted here, as Zephyr's logging takes its arguments, not a va_list:
   the string is copied with the message, as deferred logging copies one
   that isn't constant. */
static void logger_log(ebisu_logger_t* self, ebisu_log_level_t level, const char* fmt,
        va_list args)
{
    char message[CONFIG_EBISU_ZEPHYR_LOG_LINE];
    (void)self;
    vsnprintf(message, sizeof(message), fmt, args);
    switch (level) {
        case EBISU_LOG_ERROR:
            LOG_ERR("%s", message);
            break;
        case EBISU_LOG_WARNING:
            LOG_WRN("%s", message);
            break;
        case EBISU_LOG_INFO:
            LOG_INF("%s", message);
            break;
        default:
            LOG_DBG("%s", message);
            break;
    }
}

static const ebisu_logger_ops_t logger_ops = { logger_log };
static ebisu_logger_t logger = { &logger_ops };

ebisu_logger_t* ebisu_zephyr_logger(void)
{
    return &logger;
}

/* vim:set ts=4 sts=4 sw=4 et fenc=UTF-8 ff=unix: */
