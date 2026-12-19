#ifndef PICO_RTOS_KERNEL_H
#define PICO_RTOS_KERNEL_H

#include "rtos_types.h"

/* Optional port critical-section hooks (e.g., __disable_irq / __enable_irq on an MCU).
 * Nestable: hardware enter callback runs on 0->1 transition, exit runs on 1->0 transition.
 * Defaults to no-op for single-threaded host simulation.
 */
typedef void (*rtos_port_lock_fn_t)(void *ctx);

void     rtos_port_set_critical_hooks(rtos_port_lock_fn_t enter_fn,
                                      rtos_port_lock_fn_t exit_fn,
                                      void               *ctx);
void     rtos_enter_critical(void);
void     rtos_exit_critical(void);
uint32_t rtos_get_critical_nesting(void);

/* Initialize (or reset) the entire kernel state. Zero dynamic allocation. */
void rtos_init(void);

/* Configure the round-robin time slice for equal-priority tasks (must be >= 1). */
rtos_status_t rtos_set_time_slice(uint32_t ticks);

/* Create a task in the static TCB pool.
 * Priority 0 is reserved for the Idle task; user tasks use 1 .. (RTOS_MAX_PRIORITIES - 1).
 */
rtos_status_t rtos_task_create(const char     *name,
                               rtos_prio_t     priority,
                               rtos_task_fn_t  entry,
                               void           *arg,
                               rtos_tcb_t    **out_tcb);

/* Task lifecycle control */
rtos_status_t rtos_task_delay(rtos_tcb_t *task, rtos_tick_t ticks);
rtos_status_t rtos_task_yield(void);
rtos_status_t rtos_task_suspend(rtos_tcb_t *task);
rtos_status_t rtos_task_resume(rtos_tcb_t *task);
rtos_status_t rtos_task_terminate(rtos_tcb_t *task);

/* Advance the kernel by 1 tick (or N ticks):
 * 1. Increment tick counter
 * 2. Wake expired delayed/timed-out tasks
 * 3. Process software timers
 * 4. Run O(1) priority scheduler & execute the selected task for 1 tick
 */
void rtos_tick(void);
void rtos_run_ticks(uint32_t num_ticks);

/* Query current state & telemetry */
rtos_tick_t rtos_get_tick(void);
void        rtos_set_tick_for_test(rtos_tick_t tick); /* Wrap-around testing helper */
rtos_tcb_t *rtos_get_current_task(void);
rtos_tcb_t *rtos_get_idle_task(void);
void        rtos_get_stats(rtos_stats_t *out_stats);

/* Execution trace inspection */
void     rtos_trace_clear(void);
uint32_t rtos_trace_count(void);
bool     rtos_trace_get(uint32_t index, rtos_trace_entry_t *out_entry);

/* --- Internal kernel hooks used by mutex/sem/queue/timer modules --- */
void rtos_internal_ready_insert(rtos_tcb_t *task);
void rtos_internal_ready_remove(rtos_tcb_t *task);
void rtos_internal_block_task(rtos_tcb_t         *task,
                              rtos_block_reason_t reason,
                              void               *obj,
                              rtos_tick_t         timeout,
                              rtos_tcb_t        **wait_list_head);
void rtos_internal_waitlist_insert_prio(rtos_tcb_t **head, rtos_tcb_t *task);
void rtos_internal_waitlist_remove(rtos_tcb_t **head, rtos_tcb_t *task);
rtos_tcb_t *rtos_internal_waitlist_pop_highest(rtos_tcb_t **head);
void rtos_internal_wake_task(rtos_tcb_t *task, rtos_status_t result);
void rtos_internal_change_effective_prio(rtos_tcb_t *task, rtos_prio_t new_prio, bool is_boost);
void rtos_internal_trace_record(rtos_tcb_t *task, rtos_trace_event_type_t type);
void rtos_internal_timers_process(rtos_tick_t now);

#endif /* PICO_RTOS_KERNEL_H */
