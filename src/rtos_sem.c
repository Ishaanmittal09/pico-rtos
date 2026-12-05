#include "rtos_sem.h"

#include <string.h>

#include "rtos_kernel.h"

rtos_status_t rtos_sem_init(rtos_sem_t *sem, uint32_t initial_count, uint32_t max_count) {
    if (sem == NULL || max_count == 0U || initial_count > max_count) {
        return RTOS_ERR_PARAM;
    }
    memset(sem, 0, sizeof(*sem));
    sem->count     = initial_count;
    sem->max_count = max_count;
    return RTOS_OK;
}

rtos_status_t rtos_sem_take(rtos_sem_t *sem, rtos_tick_t timeout) {
    if (sem == NULL) {
        return RTOS_ERR_PARAM;
    }
    rtos_tcb_t *self = rtos_get_current_task();
    if (self == NULL || self == rtos_get_idle_task()) {
        return RTOS_ERR_STATE;
    }

    if (sem->count > 0U) {
        sem->count--;
        return RTOS_OK;
    }

    if (timeout == RTOS_NO_WAIT) {
        return RTOS_ERR_WOULD_BLOCK;
    }

    rtos_internal_block_task(self, RTOS_BLOCK_SEM, sem, timeout, &sem->wait_list);
    return RTOS_ERR_WOULD_BLOCK;
}

rtos_status_t rtos_sem_give(rtos_sem_t *sem) {
    if (sem == NULL) {
        return RTOS_ERR_PARAM;
    }

    rtos_tcb_t *waiter = rtos_internal_waitlist_pop_highest(&sem->wait_list);
    if (waiter != NULL) {
        /* Transfer token directly to highest-priority blocked task */
        rtos_internal_wake_task(waiter, RTOS_OK);
        return RTOS_OK;
    }

    if (sem->count >= sem->max_count) {
        return RTOS_ERR_FULL;
    }
    sem->count++;
    return RTOS_OK;
}

uint32_t rtos_sem_get_count(const rtos_sem_t *sem) {
    return (sem != NULL) ? sem->count : 0U;
}

void rtos_sem_on_waiter_timeout(rtos_sem_t *sem, rtos_tcb_t *task) {
    if (sem == NULL || task == NULL) {
        return;
    }
    rtos_internal_waitlist_remove(&sem->wait_list, task);
}
