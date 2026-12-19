#include "rtos_kernel.h"

#include <string.h>

#include "rtos_mutex.h"
#include "rtos_queue.h"
#include "rtos_sem.h"
#include "rtos_timer.h"

#if RTOS_MAX_PRIORITIES > 32U
#error "RTOS_MAX_PRIORITIES must be <= 32 for 32-bit O(1) priority bitmap"
#endif

/* Static kernel pools (zero dynamic memory allocation) */
static rtos_tcb_t  g_tcb_pool[RTOS_MAX_TASKS];
static rtos_tcb_t  g_idle_tcb;
static uint8_t     g_task_count;

/* O(1) Priority Ready Queue: bitmask + doubly-linked FIFO per priority level */
static uint32_t    g_ready_bitmap;
static rtos_tcb_t *g_ready_head[RTOS_MAX_PRIORITIES];
static rtos_tcb_t *g_ready_tail[RTOS_MAX_PRIORITIES];

/* Scheduler state */
static rtos_tcb_t *g_current;
static rtos_tcb_t *g_last_ran;
static rtos_tick_t g_tick;
static uint32_t    g_time_slice;
static uint32_t    g_context_switches;
static uint32_t    g_idle_ticks;

/* Circular execution trace buffer */
static rtos_trace_entry_t g_trace_buf[RTOS_TRACE_CAPACITY];
static uint32_t           g_trace_head;
static uint32_t           g_trace_count;

/* Nestable port critical-section hooks */
static rtos_port_lock_fn_t g_crit_enter_fn;
static rtos_port_lock_fn_t g_crit_exit_fn;
static void               *g_crit_ctx;
static uint32_t            g_crit_nesting;

void rtos_port_set_critical_hooks(rtos_port_lock_fn_t enter_fn,
                                  rtos_port_lock_fn_t exit_fn,
                                  void               *ctx) {
    g_crit_enter_fn = enter_fn;
    g_crit_exit_fn  = exit_fn;
    g_crit_ctx      = ctx;
}

void rtos_enter_critical(void) {
    if (g_crit_nesting == 0U && g_crit_enter_fn != NULL) {
        g_crit_enter_fn(g_crit_ctx);
    }
    g_crit_nesting++;
}

void rtos_exit_critical(void) {
    if (g_crit_nesting == 0U) {
        return;
    }
    g_crit_nesting--;
    if (g_crit_nesting == 0U && g_crit_exit_fn != NULL) {
        g_crit_exit_fn(g_crit_ctx);
    }
}

uint32_t rtos_get_critical_nesting(void) {
    return g_crit_nesting;
}

static void idle_task_entry(rtos_tcb_t *self, void *arg) {
    (void)self;
    (void)arg;
    /* In a real MCU, this executes WFI (Wait For Interrupt). */
}

static rtos_prio_t highest_ready_prio(void) {
#if defined(__GNUC__) || defined(__clang__)
    return (rtos_prio_t)(31U - (uint32_t)__builtin_clz(g_ready_bitmap));
#else
    for (int p = (int)RTOS_MAX_PRIORITIES - 1; p >= 0; --p) {
        if ((g_ready_bitmap & (1U << (uint32_t)p)) != 0U) {
            return (rtos_prio_t)p;
        }
    }
    return 0U;
#endif
}

static void ready_push_front(rtos_tcb_t *task) {
    rtos_prio_t p = task->effective_priority;
    task->prev    = NULL;
    task->next    = g_ready_head[p];
    if (g_ready_head[p] != NULL) {
        g_ready_head[p]->prev = task;
    } else {
        g_ready_tail[p] = task;
    }
    g_ready_head[p] = task;
    g_ready_bitmap |= (1U << p);
}

void rtos_internal_ready_insert(rtos_tcb_t *task) {
    rtos_prio_t p = task->effective_priority;
    task->state   = RTOS_TASK_READY;
    task->next    = NULL;
    task->prev    = g_ready_tail[p];
    if (g_ready_tail[p] != NULL) {
        g_ready_tail[p]->next = task;
    } else {
        g_ready_head[p] = task;
    }
    g_ready_tail[p] = task;
    g_ready_bitmap |= (1U << p);
}

void rtos_internal_ready_remove(rtos_tcb_t *task) {
    rtos_prio_t p = task->effective_priority;
    if (task->prev != NULL) {
        task->prev->next = task->next;
    } else if (g_ready_head[p] == task) {
        g_ready_head[p] = task->next;
    }
    if (task->next != NULL) {
        task->next->prev = task->prev;
    } else if (g_ready_tail[p] == task) {
        g_ready_tail[p] = task->prev;
    }
    task->prev = NULL;
    task->next = NULL;

    if (g_ready_head[p] == NULL) {
        g_ready_bitmap &= ~(1U << p);
    }
}

static rtos_tcb_t *ready_pop_head(rtos_prio_t p) {
    rtos_tcb_t *task = g_ready_head[p];
    if (task != NULL) {
        rtos_internal_ready_remove(task);
    }
    return task;
}

void rtos_internal_waitlist_insert_prio(rtos_tcb_t **head, rtos_tcb_t *task) {
    task->prev = NULL;
    task->next = NULL;

    if (*head == NULL || task->effective_priority > (*head)->effective_priority) {
        task->next = *head;
        if (*head != NULL) {
            (*head)->prev = task;
        }
        *head = task;
        return;
    }

    rtos_tcb_t *curr = *head;
    while (curr->next != NULL && curr->next->effective_priority >= task->effective_priority) {
        curr = curr->next;
    }
    task->next = curr->next;
    task->prev = curr;
    if (curr->next != NULL) {
        curr->next->prev = task;
    }
    curr->next = task;
}

void rtos_internal_waitlist_remove(rtos_tcb_t **head, rtos_tcb_t *task) {
    if (task->prev != NULL) {
        task->prev->next = task->next;
    } else if (*head == task) {
        *head = task->next;
    }
    if (task->next != NULL) {
        task->next->prev = task->prev;
    }
    task->prev = NULL;
    task->next = NULL;
}

rtos_tcb_t *rtos_internal_waitlist_pop_highest(rtos_tcb_t **head) {
    rtos_tcb_t *task = *head;
    if (task != NULL) {
        rtos_internal_waitlist_remove(head, task);
    }
    return task;
}

void rtos_internal_trace_record(rtos_tcb_t *task, rtos_trace_event_type_t type) {
    if (task == NULL) {
        return;
    }
    uint32_t idx                 = g_trace_head & (RTOS_TRACE_CAPACITY - 1U);
    g_trace_buf[idx].tick        = g_tick;
    g_trace_buf[idx].task_id     = task->id;
    g_trace_buf[idx].effective_prio = task->effective_priority;
    g_trace_buf[idx].type        = type;
    g_trace_head++;
    if (g_trace_count < RTOS_TRACE_CAPACITY) {
        g_trace_count++;
    }
}

void rtos_internal_block_task(rtos_tcb_t         *task,
                              rtos_block_reason_t reason,
                              void               *obj,
                              rtos_tick_t         timeout,
                              rtos_tcb_t        **wait_list_head) {
    if (task->state == RTOS_TASK_READY) {
        rtos_internal_ready_remove(task);
    }
    task->state        = RTOS_TASK_BLOCKED;
    task->block_reason = reason;
    task->blocked_obj  = obj;
    task->wait_result  = RTOS_OK;

    if (timeout != RTOS_WAIT_FOREVER) {
        task->has_timeout = true;
        task->wake_tick   = g_tick + timeout;
    } else {
        task->has_timeout = false;
        task->wake_tick   = 0U;
    }

    if (wait_list_head != NULL) {
        rtos_internal_waitlist_insert_prio(wait_list_head, task);
    }

    if (g_current == task) {
        g_current = NULL;
    }
    rtos_internal_trace_record(task, RTOS_TRACE_BLOCK);
}

void rtos_internal_wake_task(rtos_tcb_t *task, rtos_status_t result) {
    if (task == NULL || task->state != RTOS_TASK_BLOCKED) {
        return;
    }
    task->block_reason = RTOS_BLOCK_NONE;
    task->blocked_obj  = NULL;
    task->has_timeout  = false;
    task->wait_result  = result;
    rtos_internal_ready_insert(task);
    rtos_internal_trace_record(task, RTOS_TRACE_WAKE);
}

void rtos_internal_change_effective_prio(rtos_tcb_t *task, rtos_prio_t new_prio, bool is_boost) {
    if (task == NULL || task->effective_priority == new_prio) {
        return;
    }
    if (task->state == RTOS_TASK_READY) {
        rtos_internal_ready_remove(task);
        task->effective_priority = new_prio;
        rtos_internal_ready_insert(task);
    } else {
        task->effective_priority = new_prio;
    }
    rtos_internal_trace_record(task, is_boost ? RTOS_TRACE_PI_BOOST : RTOS_TRACE_PI_RESTORE);
}

void rtos_init(void) {
    memset(g_tcb_pool, 0, sizeof(g_tcb_pool));
    memset(&g_idle_tcb, 0, sizeof(g_idle_tcb));
    memset(g_ready_head, 0, sizeof(g_ready_head));
    memset(g_ready_tail, 0, sizeof(g_ready_tail));
    memset(g_trace_buf, 0, sizeof(g_trace_buf));

    g_task_count       = 0U;
    g_ready_bitmap     = 0U;
    g_current          = NULL;
    g_last_ran         = NULL;
    g_tick             = 0U;
    g_time_slice       = RTOS_DEFAULT_TIME_SLICE;
    g_context_switches = 0U;
    g_idle_ticks       = 0U;
    g_trace_head       = 0U;
    g_trace_count      = 0U;
    g_crit_enter_fn    = NULL;
    g_crit_exit_fn     = NULL;
    g_crit_ctx         = NULL;
    g_crit_nesting     = 0U;

    g_idle_tcb.id                 = 0U;
    g_idle_tcb.name               = "IDLE";
    g_idle_tcb.state              = RTOS_TASK_READY;
    g_idle_tcb.base_priority      = 0U;
    g_idle_tcb.effective_priority = 0U;
    g_idle_tcb.entry              = idle_task_entry;

    rtos_internal_timers_reset();
}

rtos_status_t rtos_set_time_slice(uint32_t ticks) {
    if (ticks == 0U) {
        return RTOS_ERR_PARAM;
    }
    g_time_slice = ticks;
    return RTOS_OK;
}

rtos_status_t rtos_task_create(const char     *name,
                               rtos_prio_t     priority,
                               rtos_task_fn_t  entry,
                               void           *arg,
                               rtos_tcb_t    **out_tcb) {
    if (name == NULL || entry == NULL || priority == 0U || priority >= RTOS_MAX_PRIORITIES) {
        return RTOS_ERR_PARAM;
    }
    if (g_task_count >= RTOS_MAX_TASKS) {
        return RTOS_ERR_FULL;
    }

    rtos_tcb_t *tcb = &g_tcb_pool[g_task_count];
    memset(tcb, 0, sizeof(*tcb));
    tcb->id                 = (uint8_t)(g_task_count + 1U);
    tcb->name               = name;
    tcb->base_priority      = priority;
    tcb->effective_priority = priority;
    tcb->entry              = entry;
    tcb->arg                = arg;
    tcb->time_slice_rem     = g_time_slice;

    g_task_count++;
    rtos_internal_ready_insert(tcb);

    if (out_tcb != NULL) {
        *out_tcb = tcb;
    }
    return RTOS_OK;
}

rtos_status_t rtos_task_delay(rtos_tcb_t *task, rtos_tick_t ticks) {
    if (task == NULL) {
        task = g_current;
    }
    if (task == NULL || task == &g_idle_tcb) {
        return RTOS_ERR_PARAM;
    }
    if (ticks == 0U) {
        return rtos_task_yield();
    }
    rtos_internal_block_task(task, RTOS_BLOCK_DELAY, NULL, ticks, NULL);
    return RTOS_OK;
}

rtos_status_t rtos_task_yield(void) {
    if (g_current == NULL || g_current == &g_idle_tcb) {
        return RTOS_ERR_STATE;
    }
    rtos_tcb_t *self     = g_current;
    self->time_slice_rem = g_time_slice;
    g_current            = NULL;
    rtos_internal_ready_insert(self);
    return RTOS_OK;
}

rtos_status_t rtos_task_suspend(rtos_tcb_t *task) {
    if (task == NULL || task == &g_idle_tcb) {
        return RTOS_ERR_PARAM;
    }
    if (task->state == RTOS_TASK_TERMINATED || task->state == RTOS_TASK_SUSPENDED) {
        return RTOS_ERR_STATE;
    }
    if (task->state == RTOS_TASK_READY) {
        rtos_internal_ready_remove(task);
    } else if (task->state == RTOS_TASK_RUNNING) {
        g_current = NULL;
    } else if (task->state == RTOS_TASK_BLOCKED) {
        return RTOS_ERR_STATE;
    }
    task->state = RTOS_TASK_SUSPENDED;
    return RTOS_OK;
}

rtos_status_t rtos_task_resume(rtos_tcb_t *task) {
    if (task == NULL || task == &g_idle_tcb) {
        return RTOS_ERR_PARAM;
    }
    if (task->state != RTOS_TASK_SUSPENDED) {
        return RTOS_ERR_STATE;
    }
    rtos_internal_ready_insert(task);
    return RTOS_OK;
}

rtos_status_t rtos_task_terminate(rtos_tcb_t *task) {
    if (task == NULL) {
        task = g_current;
    }
    if (task == NULL || task == &g_idle_tcb) {
        return RTOS_ERR_PARAM;
    }
    if (task->state == RTOS_TASK_READY) {
        rtos_internal_ready_remove(task);
    } else if (task->state == RTOS_TASK_RUNNING) {
        g_current = NULL;
    }
    task->state = RTOS_TASK_TERMINATED;
    return RTOS_OK;
}

static void process_timeouts(void) {
    for (uint8_t i = 0U; i < g_task_count; ++i) {
        rtos_tcb_t *t = &g_tcb_pool[i];
        if (t->state == RTOS_TASK_BLOCKED && t->has_timeout &&
            rtos_tick_reached(g_tick, t->wake_tick)) {
            rtos_block_reason_t reason = t->block_reason;
            void               *obj    = t->blocked_obj;

            if (reason == RTOS_BLOCK_DELAY) {
                rtos_internal_wake_task(t, RTOS_OK);
            } else if (reason == RTOS_BLOCK_MUTEX) {
                rtos_mutex_on_waiter_timeout((rtos_mutex_t *)obj, t);
                rtos_internal_wake_task(t, RTOS_ERR_TIMEOUT);
            } else if (reason == RTOS_BLOCK_SEM) {
                rtos_sem_on_waiter_timeout((rtos_sem_t *)obj, t);
                rtos_internal_wake_task(t, RTOS_ERR_TIMEOUT);
            } else if (reason == RTOS_BLOCK_QUEUE_SEND) {
                rtos_queue_on_waiter_timeout((rtos_queue_t *)obj, t, true);
                rtos_internal_wake_task(t, RTOS_ERR_TIMEOUT);
            } else if (reason == RTOS_BLOCK_QUEUE_RECV) {
                rtos_queue_on_waiter_timeout((rtos_queue_t *)obj, t, false);
                rtos_internal_wake_task(t, RTOS_ERR_TIMEOUT);
            }
        }
    }
}

static void schedule_next(void) {
    if (g_current != NULL && g_current != &g_idle_tcb && g_current->state == RTOS_TASK_RUNNING) {
        if (g_ready_bitmap != 0U) {
            rtos_prio_t top = highest_ready_prio();
            if (top > g_current->effective_priority) {
                /* Preempt current task: keep it at head of its priority queue */
                rtos_tcb_t *preempted = g_current;
                preempted->state      = RTOS_TASK_READY;
                ready_push_front(preempted);
                rtos_internal_trace_record(preempted, RTOS_TRACE_PREEMPT);

                g_current                 = ready_pop_head(top);
                g_current->state          = RTOS_TASK_RUNNING;
                g_current->time_slice_rem = g_time_slice;
                g_current->activations++;
            } else if (g_current->time_slice_rem == 0U &&
                       g_ready_head[g_current->effective_priority] != NULL) {
                /* Round-robin rotation among equal-priority peers */
                rtos_tcb_t *prev     = g_current;
                prev->time_slice_rem = g_time_slice;
                rtos_internal_ready_insert(prev);

                g_current                 = ready_pop_head(prev->effective_priority);
                g_current->state          = RTOS_TASK_RUNNING;
                g_current->time_slice_rem = g_time_slice;
                g_current->activations++;
            }
        }
    } else {
        if (g_ready_bitmap != 0U) {
            rtos_prio_t top           = highest_ready_prio();
            g_current                 = ready_pop_head(top);
            g_current->state          = RTOS_TASK_RUNNING;
            g_current->time_slice_rem = g_time_slice;
            g_current->activations++;
        } else {
            g_current        = &g_idle_tcb;
            g_current->state = RTOS_TASK_RUNNING;
        }
    }

    if (g_current != g_last_ran && g_last_ran != NULL) {
        g_context_switches++;
    }
    g_last_ran = g_current;
}

void rtos_tick(void) {
    g_tick++;
    process_timeouts();
    rtos_internal_timers_process(g_tick);
    schedule_next();

    rtos_tcb_t *running = g_current;
    rtos_internal_trace_record(running, RTOS_TRACE_RUN);
    running->run_ticks++;
    if (running == &g_idle_tcb) {
        g_idle_ticks++;
    }
    if (running->time_slice_rem > 0U) {
        running->time_slice_rem--;
    }

    if (running->entry != NULL) {
        running->entry(running, running->arg);
    }
}

void rtos_run_ticks(uint32_t num_ticks) {
    for (uint32_t i = 0U; i < num_ticks; ++i) {
        rtos_tick();
    }
}

rtos_tick_t rtos_get_tick(void) {
    return g_tick;
}

void rtos_set_tick_for_test(rtos_tick_t tick) {
    g_tick = tick;
}

rtos_tcb_t *rtos_get_current_task(void) {
    return g_current;
}

rtos_tcb_t *rtos_get_idle_task(void) {
    return &g_idle_tcb;
}

void rtos_get_stats(rtos_stats_t *out_stats) {
    if (out_stats == NULL) {
        return;
    }
    uint32_t active = 0U;
    for (uint8_t i = 0U; i < g_task_count; ++i) {
        if (g_tcb_pool[i].state != RTOS_TASK_UNUSED &&
            g_tcb_pool[i].state != RTOS_TASK_TERMINATED) {
            active++;
        }
    }
    out_stats->current_tick     = g_tick;
    out_stats->context_switches = g_context_switches;
    out_stats->idle_ticks       = g_idle_ticks;
    out_stats->active_tasks     = active;
}

void rtos_trace_clear(void) {
    g_trace_head  = 0U;
    g_trace_count = 0U;
}

uint32_t rtos_trace_count(void) {
    return g_trace_count;
}

bool rtos_trace_get(uint32_t index, rtos_trace_entry_t *out_entry) {
    if (out_entry == NULL || index >= g_trace_count) {
        return false;
    }
    uint32_t start = (g_trace_head - g_trace_count) & (RTOS_TRACE_CAPACITY - 1U);
    uint32_t pos   = (start + index) & (RTOS_TRACE_CAPACITY - 1U);
    *out_entry     = g_trace_buf[pos];
    return true;
}
