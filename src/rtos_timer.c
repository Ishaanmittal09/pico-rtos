#include "rtos_timer.h"

#include <string.h>

#include "rtos_kernel.h"

static rtos_timer_t *g_timers[RTOS_MAX_TIMERS];
static uint32_t      g_timer_count;

void rtos_internal_timers_reset(void) {
    memset(g_timers, 0, sizeof(g_timers));
    g_timer_count = 0U;
}

rtos_status_t rtos_timer_create(rtos_timer_t     *timer,
                                rtos_timer_mode_t mode,
                                rtos_tick_t       period,
                                rtos_timer_cb_t   callback,
                                void             *arg) {
    if (timer == NULL || period == 0U || callback == NULL) {
        return RTOS_ERR_PARAM;
    }
    if (g_timer_count >= RTOS_MAX_TIMERS) {
        return RTOS_ERR_FULL;
    }

    memset(timer, 0, sizeof(*timer));
    timer->registered = true;
    timer->active     = false;
    timer->mode       = mode;
    timer->period     = period;
    timer->callback   = callback;
    timer->arg        = arg;

    g_timers[g_timer_count++] = timer;
    return RTOS_OK;
}

rtos_status_t rtos_timer_start(rtos_timer_t *timer) {
    if (timer == NULL || !timer->registered) {
        return RTOS_ERR_PARAM;
    }
    timer->expiry_tick = rtos_get_tick() + timer->period;
    timer->active      = true;
    return RTOS_OK;
}

rtos_status_t rtos_timer_stop(rtos_timer_t *timer) {
    if (timer == NULL || !timer->registered) {
        return RTOS_ERR_PARAM;
    }
    timer->active = false;
    return RTOS_OK;
}

rtos_status_t rtos_timer_reset(rtos_timer_t *timer) {
    if (timer == NULL || !timer->registered) {
        return RTOS_ERR_PARAM;
    }
    timer->expiry_tick = rtos_get_tick() + timer->period;
    timer->active      = true;
    return RTOS_OK;
}

void rtos_internal_timers_process(rtos_tick_t now) {
    for (uint32_t i = 0U; i < g_timer_count; ++i) {
        rtos_timer_t *t = g_timers[i];
        if (t != NULL && t->active && rtos_tick_reached(now, t->expiry_tick)) {
            t->fire_count++;
            if (t->mode == RTOS_TIMER_PERIODIC) {
                t->expiry_tick = now + t->period;
            } else {
                t->active = false;
            }
            if (t->callback != NULL) {
                t->callback(t, t->arg);
            }
        }
    }
}
