#ifndef PICO_RTOS_TIMER_H
#define PICO_RTOS_TIMER_H

#include "rtos_types.h"

typedef enum {
    RTOS_TIMER_ONESHOT = 0,
    RTOS_TIMER_PERIODIC
} rtos_timer_mode_t;

struct rtos_timer {
    bool              registered;
    bool              active;
    rtos_timer_mode_t mode;
    rtos_tick_t       period;
    rtos_tick_t       expiry_tick;
    rtos_timer_cb_t   callback;
    void             *arg;
    uint32_t          fire_count;
};

/* Initialize and register a software timer with the kernel (static table, zero malloc). */
rtos_status_t rtos_timer_create(rtos_timer_t     *timer,
                                rtos_timer_mode_t mode,
                                rtos_tick_t       period,
                                rtos_timer_cb_t   callback,
                                void             *arg);

rtos_status_t rtos_timer_start(rtos_timer_t *timer);
rtos_status_t rtos_timer_stop(rtos_timer_t *timer);
rtos_status_t rtos_timer_reset(rtos_timer_t *timer);

/* Internal: reset global timer table on rtos_init(). */
void rtos_internal_timers_reset(void);

#endif /* PICO_RTOS_TIMER_H */
