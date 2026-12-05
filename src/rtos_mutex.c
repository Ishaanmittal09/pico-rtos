#include "rtos_mutex.h"

#include <string.h>

#include "rtos_kernel.h"

static void owned_list_add(rtos_tcb_t *owner, rtos_mutex_t *mutex) {
    mutex->next_owned    = owner->owned_mutexes;
    owner->owned_mutexes = mutex;
}

static void owned_list_remove(rtos_tcb_t *owner, rtos_mutex_t *mutex) {
    rtos_mutex_t **pp = &owner->owned_mutexes;
    while (*pp != NULL) {
        if (*pp == mutex) {
            *pp               = mutex->next_owned;
            mutex->next_owned = NULL;
            return;
        }
        pp = &((*pp)->next_owned);
    }
}

static void recompute_owner_priority(rtos_tcb_t *owner) {
    if (owner == NULL) {
        return;
    }
    rtos_prio_t max_prio = owner->base_priority;
    rtos_mutex_t *m      = owner->owned_mutexes;
    while (m != NULL) {
        if (m->priority_inheritance && m->wait_list != NULL) {
            if (m->wait_list->effective_priority > max_prio) {
                max_prio = m->wait_list->effective_priority;
            }
        }
        m = m->next_owned;
    }
    bool is_boost = (max_prio > owner->effective_priority);
    rtos_internal_change_effective_prio(owner, max_prio, is_boost);
}

rtos_status_t rtos_mutex_init(rtos_mutex_t *mutex, bool priority_inheritance) {
    if (mutex == NULL) {
        return RTOS_ERR_PARAM;
    }
    memset(mutex, 0, sizeof(*mutex));
    mutex->priority_inheritance = priority_inheritance;
    return RTOS_OK;
}

rtos_status_t rtos_mutex_lock(rtos_mutex_t *mutex, rtos_tick_t timeout) {
    if (mutex == NULL) {
        return RTOS_ERR_PARAM;
    }
    rtos_tcb_t *self = rtos_get_current_task();
    if (self == NULL || self == rtos_get_idle_task()) {
        return RTOS_ERR_STATE;
    }

    if (!mutex->locked) {
        mutex->locked = true;
        mutex->owner  = self;
        owned_list_add(self, mutex);
        return RTOS_OK;
    }

    if (mutex->owner == self) {
        return RTOS_ERR_DEADLOCK;
    }

    if (timeout == RTOS_NO_WAIT) {
        return RTOS_ERR_WOULD_BLOCK;
    }

    /* Priority Inheritance: boost the current owner if we have higher priority */
    if (mutex->priority_inheritance &&
        self->effective_priority > mutex->owner->effective_priority) {
        rtos_internal_change_effective_prio(mutex->owner, self->effective_priority, true);
    }

    rtos_internal_block_task(self, RTOS_BLOCK_MUTEX, mutex, timeout, &mutex->wait_list);
    return RTOS_ERR_WOULD_BLOCK;
}

rtos_status_t rtos_mutex_unlock(rtos_mutex_t *mutex) {
    if (mutex == NULL) {
        return RTOS_ERR_PARAM;
    }
    rtos_tcb_t *self = rtos_get_current_task();
    if (!mutex->locked || mutex->owner != self) {
        return RTOS_ERR_OWNERSHIP;
    }

    owned_list_remove(self, mutex);
    recompute_owner_priority(self);

    rtos_tcb_t *next_owner = rtos_internal_waitlist_pop_highest(&mutex->wait_list);
    if (next_owner != NULL) {
        mutex->locked = true;
        mutex->owner  = next_owner;
        owned_list_add(next_owner, mutex);
        rtos_internal_wake_task(next_owner, RTOS_OK);
        recompute_owner_priority(next_owner);
    } else {
        mutex->locked = false;
        mutex->owner  = NULL;
    }

    return RTOS_OK;
}

void rtos_mutex_on_waiter_timeout(rtos_mutex_t *mutex, rtos_tcb_t *task) {
    if (mutex == NULL || task == NULL) {
        return;
    }
    rtos_internal_waitlist_remove(&mutex->wait_list, task);
    if (mutex->owner != NULL) {
        recompute_owner_priority(mutex->owner);
    }
}
