#include "ebisu_freertos.h"

#include <ebisu_object.h>

#include <limits.h>

#ifdef ESP_PLATFORM
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <freertos/task.h>
#else
#include <FreeRTOS.h>
#include <semphr.h>
#include <task.h>
#endif

#if configUSE_MUTEXES != 1
#error "ebisu_freertos_lock_t is a FreeRTOS mutex: set configUSE_MUTEXES to 1."
#endif
#if INCLUDE_vTaskDelay != 1
#error "The system's delays are vTaskDelay(): set INCLUDE_vTaskDelay to 1."
#endif
#if EBISU_FREERTOS_DYNAMIC_ALLOCATION && INCLUDE_vTaskDelete != 1
#error "The system's tasks delete themselves when they end: set INCLUDE_vTaskDelete to 1."
#endif

#if EBISU_FREERTOS_DYNAMIC_ALLOCATION

/* What a task runs, for task_main(): a FreeRTOS task returns nothing, and is
   deleted rather than return. */
typedef struct task_start_t {
    EBISU_TASK_ENTRY entry;
    void* param;
} task_start_t;

static void task_main(void* arg)
{
    task_start_t start = *(task_start_t*)arg;
    vPortFree(arg);
    (void)start.entry(start.param);
    vTaskDelete(NULL);
}

static ebisu_task_code_t task_create(
        ebisu_system_t* self,
        const char* name,
        EBISU_TASK_ENTRY entry,
        void* entry_param)
{
    ebisu_freertos_system_t* system = EBISU_CONTAINER_OF(self, ebisu_freertos_system_t, base);
    task_start_t* start = (task_start_t*)pvPortMalloc(sizeof(*start));
    if (start == NULL) {
        return EBISU_TASK_FAIL;
    }
    start->entry = entry;
    start->param = entry_param;
    if (xTaskCreate(task_main, name, system->_stack_depth, start, system->_priority, NULL) !=
            pdPASS) {
        vPortFree(start);
        return EBISU_TASK_FAIL;
    }
    return EBISU_TASK_OK;
}

#endif /* EBISU_FREERTOS_DYNAMIC_ALLOCATION */

static void delay_ms(ebisu_system_t* self, uint32_t msec)
{
    uint64_t ticks;
    (void)self;
    if (msec == 0) {
        /* A yield. */
        vTaskDelay(0);
        return;
    }
    /* Rounded up, and a tick more: the tick under way counts as a whole one,
       so that n ticks can be a little less than n of their periods. */
    ticks = ((uint64_t)msec * configTICK_RATE_HZ + 999u) / 1000u + 1u;
    /* More than a delay takes, with ticks of 16 bits, or 32 at a rate above
       1 kHz, in turns. */
    while (ticks > 0) {
        TickType_t turn = ticks > portMAX_DELAY ? portMAX_DELAY : (TickType_t)ticks;
        vTaskDelay(turn);
        ticks -= turn;
    }
}

static uint64_t monotonic_ms(ebisu_system_t* self)
{
    TimeOut_t now;
    uint64_t ticks;
    (void)self;
    /* The tick count and the times it has overflowed, read together, as
       FreeRTOS reads them for its own timeouts. The count of overflows is a
       BaseType_t: on a port whose BaseType_t is 16 bits, with ticks of 16 too,
       the clock wraps after 2^32 ticks. Before V10, vTaskSetTimeOutState()
       reads them without a critical section of its own, and the tick count
       could overflow in between: the clock would go back by as many ticks as
       it holds. */
#if tskKERNEL_VERSION_MAJOR < 10
    taskENTER_CRITICAL();
    vTaskSetTimeOutState(&now);
    taskEXIT_CRITICAL();
#else
    vTaskSetTimeOutState(&now);
#endif
    /* Ticks of 64 bits are V11's, which configTICK_TYPE_WIDTH_IN_BITS, of V11
       too, says. A kernel before has neither, whose undefined names would
       compare equal. */
#if defined(configTICK_TYPE_WIDTH_IN_BITS) && defined(TICK_TYPE_WIDTH_64_BITS) && \
    configTICK_TYPE_WIDTH_IN_BITS == TICK_TYPE_WIDTH_64_BITS
    ticks = (uint64_t)now.xTimeOnEntering;
#else
    ticks = ((uint64_t)(UBaseType_t)now.xOverflowCount << (sizeof(TickType_t) * CHAR_BIT)) +
        now.xTimeOnEntering;
#endif
    return ticks * 1000u / configTICK_RATE_HZ;
}

#if EBISU_FREERTOS_DYNAMIC_ALLOCATION
static ebisu_lock_t* lock_create(ebisu_system_t* self);
static void lock_destroy(ebisu_system_t* self, ebisu_lock_t* lock);
#endif

/* The clock the application set: FreeRTOS keeps no time of day. */
static ebisu_clock_t* system_clock(ebisu_system_t* self)
{
    return EBISU_CONTAINER_OF(self, ebisu_freertos_system_t, base)->_clock;
}

static const ebisu_system_ops_t system_ops = {
#if EBISU_FREERTOS_DYNAMIC_ALLOCATION
    task_create,
#else
    NULL,
#endif
    delay_ms,
    monotonic_ms,
#if EBISU_FREERTOS_DYNAMIC_ALLOCATION
    lock_create,
    lock_destroy,
#else
    NULL,
    NULL,
#endif
    system_clock
};

void ebisu_freertos_system_init(
        ebisu_freertos_system_t* system,
        EBISU_FREERTOS_STACK_DEPTH_TYPE stack_depth,
        UBaseType_t priority)
{
    system->base.ops = &system_ops;
    system->_stack_depth = stack_depth;
    system->_priority = priority;
    system->_clock = NULL;
}

void ebisu_freertos_system_set_clock(ebisu_freertos_system_t* system, ebisu_clock_t* clock)
{
    system->_clock = clock;
}

static void lock(ebisu_lock_t* self)
{
    ebisu_freertos_lock_t* lock = EBISU_CONTAINER_OF(self, ebisu_freertos_lock_t, base);
    /* portMAX_DELAY waits for ever only with INCLUDE_vTaskSuspend, and is
       else a timeout like any other, of 65 seconds with ticks of 16 bits. */
    while (xSemaphoreTake(lock->_mutex, portMAX_DELAY) != pdTRUE) {
    }
}

static void unlock(ebisu_lock_t* self)
{
    ebisu_freertos_lock_t* lock = EBISU_CONTAINER_OF(self, ebisu_freertos_lock_t, base);
    (void)xSemaphoreGive(lock->_mutex);
}

static const ebisu_lock_ops_t lock_ops = {
    lock,
    unlock
};

bool ebisu_freertos_lock_init(ebisu_freertos_lock_t* lock)
{
    lock->base.ops = &lock_ops;
#if EBISU_FREERTOS_STATIC_ALLOCATION
    lock->_mutex = xSemaphoreCreateMutexStatic(&lock->_storage);
#else
    lock->_mutex = xSemaphoreCreateMutex();
#endif
    return lock->_mutex != NULL;
}

void ebisu_freertos_lock_destroy(ebisu_freertos_lock_t* lock)
{
    vSemaphoreDelete(lock->_mutex);
    lock->_mutex = NULL;
}

#if EBISU_FREERTOS_DYNAMIC_ALLOCATION

/* An ebisu_freertos_lock_t of its own, from FreeRTOS's heap, with its mutex in
   it too with EBISU_FREERTOS_STATIC_ALLOCATION. */
static ebisu_lock_t* lock_create(ebisu_system_t* self)
{
    ebisu_freertos_lock_t* lock = (ebisu_freertos_lock_t*)pvPortMalloc(sizeof(*lock));
    (void)self;
    if (lock == NULL) {
        return NULL;
    }
    if (!ebisu_freertos_lock_init(lock)) {
        vPortFree(lock);
        return NULL;
    }
    return &lock->base;
}

static void lock_destroy(ebisu_system_t* self, ebisu_lock_t* lock)
{
    ebisu_freertos_lock_t* freertos_lock = EBISU_CONTAINER_OF(lock, ebisu_freertos_lock_t, base);
    (void)self;
    ebisu_freertos_lock_destroy(freertos_lock);
    vPortFree(freertos_lock);
}

#endif /* EBISU_FREERTOS_DYNAMIC_ALLOCATION */

/* vim:set ts=4 sts=4 sw=4 et fenc=UTF-8 ff=unix: */
