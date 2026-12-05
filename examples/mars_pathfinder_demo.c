#include <stdio.h>
#include <string.h>

#include "pico_rtos.h"

/*
 * Mars Pathfinder Priority Inversion Demo (1997 classic RTOS bug)
 *
 * Three tasks share the CPU:
 *   - LOW  (prio 2): Meteorological data task — locks shared 1553 bus mutex.
 *   - MED  (prio 4): Communications/Telemetry task — CPU-heavy, does NOT use mutex.
 *   - HIGH (prio 6): Bus Management / Watchdog task — needs the bus mutex before deadline!
 *
 * We run the exact same workload twice:
 *   1. Priority Inheritance OFF -> MED preempts LOW while HIGH waits -> HIGH misses deadline!
 *   2. Priority Inheritance ON  -> LOW temporarily inherits prio 6 -> releases mutex fast -> HIGH meets deadline!
 */

typedef struct {
    rtos_mutex_t *bus_mtx;
    uint32_t      phase;
    uint32_t      work_left;
    rtos_tick_t   finish_tick;
    bool          owns_mtx;
} task_ctx_t;

static void task_low_meteo(rtos_tcb_t *self, void *arg) {
    task_ctx_t *ctx = (task_ctx_t *)arg;
    if (!ctx->owns_mtx) {
        if (rtos_mutex_lock(ctx->bus_mtx, RTOS_WAIT_FOREVER) == RTOS_OK) {
            ctx->owns_mtx = true;
        }
        return;
    }
    if (ctx->work_left > 0U) {
        ctx->work_left--;
    }
    if (ctx->work_left == 0U) {
        rtos_mutex_unlock(ctx->bus_mtx);
        ctx->owns_mtx    = false;
        ctx->finish_tick = rtos_get_tick();
        rtos_task_terminate(self);
    }
}

static void task_med_comms(rtos_tcb_t *self, void *arg) {
    task_ctx_t *ctx = (task_ctx_t *)arg;
    if (ctx->phase == 0U) {
        ctx->phase = 1U;
        rtos_task_delay(self, 3U); /* Tick 2 -> wakes at tick 5 */
        return;
    }
    if (ctx->work_left > 0U) {
        ctx->work_left--;
    }
    if (ctx->work_left == 0U) {
        ctx->finish_tick = rtos_get_tick();
        rtos_task_terminate(self);
    }
}

static void task_high_bus(rtos_tcb_t *self, void *arg) {
    task_ctx_t *ctx = (task_ctx_t *)arg;
    if (ctx->phase == 0U) {
        ctx->phase = 1U;
        rtos_task_delay(self, 3U); /* Tick 1 -> wakes at tick 4 after LOW locks bus_mtx on tick 3 */
        return;
    }
    if (ctx->phase == 1U) {
        rtos_status_t st = rtos_mutex_lock(ctx->bus_mtx, RTOS_WAIT_FOREVER);
        ctx->phase       = 2U;
        if (st != RTOS_OK) {
            return;
        }
    }
    /* Critical section on 1553 bus */
    rtos_mutex_unlock(ctx->bus_mtx);
    ctx->finish_tick = rtos_get_tick();
    rtos_task_terminate(self);
}

static void print_gantt(const char *title, uint32_t total_ticks, rtos_tcb_t *tasks[4]) {
    printf("\n%s\n", title);
    printf("Tick : ");
    for (uint32_t t = 1U; t <= total_ticks; ++t) {
        printf("%2u ", t);
    }
    printf("\n-------");
    for (uint32_t t = 1U; t <= total_ticks; ++t) {
        printf("---");
    }
    printf("\n");

    for (int row = 0; row < 4; ++row) {
        rtos_tcb_t *task = tasks[row];
        printf("%-5s: ", task->name);
        for (uint32_t t = 1U; t <= total_ticks; ++t) {
            char mark = '.';
            uint32_t n = rtos_trace_count();
            for (uint32_t i = 0U; i < n; ++i) {
                rtos_trace_entry_t e;
                if (rtos_trace_get(i, &e) && e.tick == t && e.task_id == task->id) {
                    if (e.type == RTOS_TRACE_RUN) {
                        mark = (e.effective_prio > task->base_priority) ? '*' : '#';
                    }
                }
            }
            printf(" %c ", mark);
        }
        printf("\n");
    }
    printf("Legend: '#' = running at base prio, '*' = running with INHERITED prio, '.' = waiting/idle\n");
}

static void run_demo(bool enable_pi) {
    const rtos_tick_t DEADLINE = 9U;
    const uint32_t    TICKS    = 16U;

    rtos_init();
    rtos_mutex_t bus_mtx;
    rtos_mutex_init(&bus_mtx, enable_pi);

    task_ctx_t low_ctx  = {&bus_mtx, 0U, 3U, 0U, false};
    task_ctx_t med_ctx  = {NULL,     0U, 6U, 0U, false};
    task_ctx_t high_ctx = {&bus_mtx, 0U, 0U, 0U, false};

    rtos_tcb_t *t_high = NULL;
    rtos_tcb_t *t_med  = NULL;
    rtos_tcb_t *t_low  = NULL;

    rtos_task_create("HIGH", 6U, task_high_bus,  &high_ctx, &t_high);
    rtos_task_create("MED",  4U, task_med_comms, &med_ctx,  &t_med);
    rtos_task_create("LOW",  2U, task_low_meteo, &low_ctx,  &t_low);

    rtos_run_ticks(TICKS);

    rtos_tcb_t *rows[4] = {t_high, t_med, t_low, rtos_get_idle_task()};
    print_gantt(enable_pi ? "=== Scenario B: Priority Inheritance ENABLED ==="
                          : "=== Scenario A: Priority Inheritance DISABLED (Bug) ===",
                TICKS, rows);

    rtos_stats_t stats;
    rtos_get_stats(&stats);
    printf("HIGH finished at tick %u (deadline = tick %u) -> %s\n",
           high_ctx.finish_tick,
           DEADLINE,
           (high_ctx.finish_tick <= DEADLINE) ? "DEADLINE MET" : "DEADLINE MISSED (Priority Inversion!)");
    printf("Context switches: %u | Idle ticks: %u\n", stats.context_switches, stats.idle_ticks);
}

int main(void) {
    printf("pico-rtos :: Mars Pathfinder Priority Inversion Simulation\n");
    run_demo(false);
    run_demo(true);
    return 0;
}
