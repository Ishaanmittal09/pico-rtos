#include "rtos_queue.h"

#include <string.h>

#include "rtos_kernel.h"

rtos_status_t rtos_queue_init(rtos_queue_t *queue,
                              void         *storage_buf,
                              size_t        item_size,
                              uint32_t      capacity) {
    if (queue == NULL || storage_buf == NULL || item_size == 0U || capacity == 0U) {
        return RTOS_ERR_PARAM;
    }
    memset(queue, 0, sizeof(*queue));
    queue->storage   = (uint8_t *)storage_buf;
    queue->item_size = item_size;
    queue->capacity  = capacity;
    return RTOS_OK;
}

rtos_status_t rtos_queue_send(rtos_queue_t *queue, const void *item, rtos_tick_t timeout) {
    if (queue == NULL || item == NULL) {
        return RTOS_ERR_PARAM;
    }

    if (queue->count >= queue->capacity) {
        if (timeout == RTOS_NO_WAIT) {
            return RTOS_ERR_FULL;
        }
        rtos_tcb_t *self = rtos_get_current_task();
        if (self == NULL || self == rtos_get_idle_task()) {
            return RTOS_ERR_STATE;
        }
        rtos_internal_block_task(self, RTOS_BLOCK_QUEUE_SEND, queue, timeout, &queue->send_waiters);
        return RTOS_ERR_WOULD_BLOCK;
    }

    uint8_t *dst = queue->storage + ((size_t)queue->head * queue->item_size);
    memcpy(dst, item, queue->item_size);
    queue->head = (queue->head + 1U) % queue->capacity;
    queue->count++;

    /* Wake highest-priority receiver if one is waiting */
    rtos_tcb_t *rx_waiter = rtos_internal_waitlist_pop_highest(&queue->recv_waiters);
    if (rx_waiter != NULL) {
        rtos_internal_wake_task(rx_waiter, RTOS_OK);
    }

    return RTOS_OK;
}

rtos_status_t rtos_queue_recv(rtos_queue_t *queue, void *out_item, rtos_tick_t timeout) {
    if (queue == NULL || out_item == NULL) {
        return RTOS_ERR_PARAM;
    }

    if (queue->count == 0U) {
        if (timeout == RTOS_NO_WAIT) {
            return RTOS_ERR_EMPTY;
        }
        rtos_tcb_t *self = rtos_get_current_task();
        if (self == NULL || self == rtos_get_idle_task()) {
            return RTOS_ERR_STATE;
        }
        rtos_internal_block_task(self, RTOS_BLOCK_QUEUE_RECV, queue, timeout, &queue->recv_waiters);
        return RTOS_ERR_WOULD_BLOCK;
    }

    const uint8_t *src = queue->storage + ((size_t)queue->tail * queue->item_size);
    memcpy(out_item, src, queue->item_size);
    queue->tail = (queue->tail + 1U) % queue->capacity;
    queue->count--;

    /* Wake highest-priority sender if one was waiting for space */
    rtos_tcb_t *tx_waiter = rtos_internal_waitlist_pop_highest(&queue->send_waiters);
    if (tx_waiter != NULL) {
        rtos_internal_wake_task(tx_waiter, RTOS_OK);
    }

    return RTOS_OK;
}

uint32_t rtos_queue_count(const rtos_queue_t *queue) {
    return (queue != NULL) ? queue->count : 0U;
}

bool rtos_queue_is_empty(const rtos_queue_t *queue) {
    return (queue == NULL) || (queue->count == 0U);
}

bool rtos_queue_is_full(const rtos_queue_t *queue) {
    return (queue != NULL) && (queue->count >= queue->capacity);
}

void rtos_queue_on_waiter_timeout(rtos_queue_t *queue, rtos_tcb_t *task, bool is_send) {
    if (queue == NULL || task == NULL) {
        return;
    }
    if (is_send) {
        rtos_internal_waitlist_remove(&queue->send_waiters, task);
    } else {
        rtos_internal_waitlist_remove(&queue->recv_waiters, task);
    }
}
