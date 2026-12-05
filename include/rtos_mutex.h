#ifndef PICO_RTOS_MUTEX_H
#define PICO_RTOS_MUTEX_H

#include "rtos_types.h"

struct rtos_mutex {
    bool          locked;
    bool          priority_inheritance;
    rtos_tcb_t   *owner;
    rtos_tcb_t   *wait_list;     /* Priority-ordered doubly-linked wait queue */
    rtos_mutex_t *next_owned;    /* Next mutex in owner's owned_mutexes list */
};

/* Initialize a mutex. Set priority_inheritance=true to prevent priority inversion. */
rtos_status_t rtos_mutex_init(rtos_mutex_t *mutex, bool priority_inheritance);

/* Attempt to acquire a mutex.
 * If already locked:
 *   - timeout == RTOS_NO_WAIT -> returns RTOS_ERR_WOULD_BLOCK
 *   - otherwise blocks calling task (and boosts owner's priority if PI is enabled)
 */
rtos_status_t rtos_mutex_lock(rtos_mutex_t *mutex, rtos_tick_t timeout);

/* Release a mutex. Only the current owner may unlock it (else RTOS_ERR_OWNERSHIP).
 * Restores owner's effective priority and hands ownership to highest-priority waiter.
 */
rtos_status_t rtos_mutex_unlock(rtos_mutex_t *mutex);

/* Internal: remove a timed-out waiter and recompute owner's inherited priority. */
void rtos_mutex_on_waiter_timeout(rtos_mutex_t *mutex, rtos_tcb_t *task);

#endif /* PICO_RTOS_MUTEX_H */
