#ifndef PICO_RTOS_QUEUE_H
#define PICO_RTOS_QUEUE_H

#include "rtos_types.h"

struct rtos_queue {
    uint8_t    *storage;       /* Caller-provided static byte buffer (capacity * item_size) */
    size_t      item_size;
    uint32_t    capacity;
    uint32_t    head;          /* Write index */
    uint32_t    tail;          /* Read index */
    uint32_t    count;         /* Current number of queued items */
    rtos_tcb_t *send_waiters;  /* Priority-ordered tasks waiting for space */
    rtos_tcb_t *recv_waiters;  /* Priority-ordered tasks waiting for data */
};

/* Initialize a fixed-size static message queue (zero malloc). */
rtos_status_t rtos_queue_init(rtos_queue_t *queue,
                              void         *storage_buf,
                              size_t        item_size,
                              uint32_t      capacity);

/* Enqueue an item (blocks if full and timeout > 0). */
rtos_status_t rtos_queue_send(rtos_queue_t *queue, const void *item, rtos_tick_t timeout);

/* Dequeue an item (blocks if empty and timeout > 0). */
rtos_status_t rtos_queue_recv(rtos_queue_t *queue, void *out_item, rtos_tick_t timeout);

uint32_t rtos_queue_count(const rtos_queue_t *queue);
bool     rtos_queue_is_empty(const rtos_queue_t *queue);
bool     rtos_queue_is_full(const rtos_queue_t *queue);

/* Internal timeout hooks. */
void rtos_queue_on_waiter_timeout(rtos_queue_t *queue, rtos_tcb_t *task, bool is_send);

#endif /* PICO_RTOS_QUEUE_H */
