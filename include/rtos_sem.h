#ifndef PICO_RTOS_SEM_H
#define PICO_RTOS_SEM_H

#include "rtos_types.h"

struct rtos_sem {
    uint32_t    count;
    uint32_t    max_count;
    rtos_tcb_t *wait_list; /* Priority-ordered wait queue */
};

/* Initialize a counting semaphore (for a binary semaphore, pass max_count = 1). */
rtos_status_t rtos_sem_init(rtos_sem_t *sem, uint32_t initial_count, uint32_t max_count);

/* Decrement semaphore or block until signaled or timeout expires. */
rtos_status_t rtos_sem_take(rtos_sem_t *sem, rtos_tick_t timeout);

/* Increment semaphore (or wake highest-priority blocked waiter).
 * Non-blocking; brackets shared wait-list & count updates with port critical-section hooks
 * (interrupt-safe when an MCU interrupt-masking port hook is registered).
 */
rtos_status_t rtos_sem_give(rtos_sem_t *sem);

/* Query current semaphore count. */
uint32_t rtos_sem_get_count(const rtos_sem_t *sem);

/* Internal timeout hook. */
void rtos_sem_on_waiter_timeout(rtos_sem_t *sem, rtos_tcb_t *task);

#endif /* PICO_RTOS_SEM_H */
