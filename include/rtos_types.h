#ifndef PICO_RTOS_TYPES_H
#define PICO_RTOS_TYPES_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "rtos_config.h"

typedef uint32_t rtos_tick_t;
typedef uint8_t  rtos_prio_t;

#define RTOS_NO_WAIT      ((rtos_tick_t)0U)
#define RTOS_WAIT_FOREVER ((rtos_tick_t)UINT32_MAX)

/* Wrap-around-safe tick comparison: returns true if `a` has reached or passed `b`. */
static inline bool rtos_tick_reached(rtos_tick_t now, rtos_tick_t target) {
    return (int32_t)(now - target) >= 0;
}

typedef enum {
    RTOS_OK = 0,
    RTOS_ERR_PARAM,
    RTOS_ERR_FULL,
    RTOS_ERR_EMPTY,
    RTOS_ERR_TIMEOUT,
    RTOS_ERR_WOULD_BLOCK,
    RTOS_ERR_OWNERSHIP,
    RTOS_ERR_STATE,
    RTOS_ERR_DEADLOCK
} rtos_status_t;

typedef enum {
    RTOS_TASK_UNUSED = 0,
    RTOS_TASK_READY,
    RTOS_TASK_RUNNING,
    RTOS_TASK_BLOCKED,
    RTOS_TASK_SUSPENDED,
    RTOS_TASK_TERMINATED
} rtos_task_state_t;

typedef enum {
    RTOS_BLOCK_NONE = 0,
    RTOS_BLOCK_DELAY,
    RTOS_BLOCK_MUTEX,
    RTOS_BLOCK_SEM,
    RTOS_BLOCK_QUEUE_SEND,
    RTOS_BLOCK_QUEUE_RECV
} rtos_block_reason_t;

typedef struct rtos_tcb   rtos_tcb_t;
typedef struct rtos_mutex rtos_mutex_t;
typedef struct rtos_sem   rtos_sem_t;
typedef struct rtos_queue rtos_queue_t;
typedef struct rtos_timer rtos_timer_t;

typedef void (*rtos_task_fn_t)(rtos_tcb_t *self, void *arg);
typedef void (*rtos_timer_cb_t)(rtos_timer_t *timer, void *arg);

/* Task Control Block (TCB) — statically allocated inside the kernel pool. */
struct rtos_tcb {
    uint8_t             id;
    const char         *name;
    rtos_task_state_t   state;
    rtos_prio_t         base_priority;
    rtos_prio_t         effective_priority;

    rtos_task_fn_t      entry;
    void               *arg;

    /* Round-robin time slice remaining in ticks */
    uint32_t            time_slice_rem;

    /* Blocking / timeout state */
    rtos_block_reason_t block_reason;
    void               *blocked_obj;
    bool                has_timeout;
    rtos_tick_t         wake_tick;
    rtos_status_t       wait_result;

    /* Intrusive linked-list pointers (ready queue or object wait queue) */
    rtos_tcb_t         *next;
    rtos_tcb_t         *prev;

    /* Linked list of mutexes currently owned by this task (for priority inheritance) */
    rtos_mutex_t       *owned_mutexes;

    /* Per-task telemetry */
    uint32_t            run_ticks;
    uint32_t            activations;
};

typedef enum {
    RTOS_TRACE_RUN = 0,
    RTOS_TRACE_PREEMPT,
    RTOS_TRACE_BLOCK,
    RTOS_TRACE_WAKE,
    RTOS_TRACE_PI_BOOST,
    RTOS_TRACE_PI_RESTORE
} rtos_trace_event_type_t;

typedef struct {
    rtos_tick_t             tick;
    uint8_t                 task_id;
    rtos_prio_t             effective_prio;
    rtos_trace_event_type_t type;
} rtos_trace_entry_t;

typedef struct {
    rtos_tick_t current_tick;
    uint32_t    context_switches;
    uint32_t    idle_ticks;
    uint32_t    active_tasks;
} rtos_stats_t;

#endif /* PICO_RTOS_TYPES_H */
