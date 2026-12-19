#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "pico_rtos.h"

static uint32_t g_tests_run    = 0U;
static uint32_t g_tests_failed = 0U;

#define ASSERT_TRUE(cond, msg)                                                           \
    do {                                                                                 \
        g_tests_run++;                                                                   \
        if (!(cond)) {                                                                   \
            g_tests_failed++;                                                            \
            fprintf(stderr, "  [FAIL] %s:%d: %s\n", __FILE__, __LINE__, (msg));          \
        }                                                                                \
    } while (0)

#define ASSERT_EQ(a, b, msg)                                                             \
    do {                                                                                 \
        g_tests_run++;                                                                   \
        if ((a) != (b)) {                                                                \
            g_tests_failed++;                                                            \
            fprintf(stderr, "  [FAIL] %s:%d: %s (got %ld, expected %ld)\n",              \
                    __FILE__, __LINE__, (msg), (long)(a), (long)(b));                    \
        }                                                                                \
    } while (0)

/* -------------------------------------------------------------------------
 * Test 1: O(1) Strict Priority Preemption
 * ------------------------------------------------------------------------- */
typedef struct {
    uint32_t steps;
    uint32_t limit;
} counter_ctx_t;

static void task_run_n_then_exit(rtos_tcb_t *self, void *arg) {
    counter_ctx_t *ctx = (counter_ctx_t *)arg;
    ctx->steps++;
    if (ctx->steps >= ctx->limit) {
        rtos_task_terminate(self);
    }
}

static void test_priority_preemption(void) {
    printf("Test 1: Strict priority preemption...\n");
    rtos_init();

    counter_ctx_t low_ctx  = {0, 3};
    counter_ctx_t high_ctx = {0, 3};
    rtos_tcb_t   *t_low    = NULL;
    rtos_tcb_t   *t_high   = NULL;

    ASSERT_EQ(rtos_task_create("LOW", 2U, task_run_n_then_exit, &low_ctx, &t_low), RTOS_OK, "create low");
    rtos_run_ticks(1U);
    ASSERT_EQ(low_ctx.steps, 1U, "low ran tick 1");

    /* Spawn higher priority task: must preempt LOW on tick 2 */
    ASSERT_EQ(rtos_task_create("HIGH", 6U, task_run_n_then_exit, &high_ctx, &t_high), RTOS_OK, "create high");
    rtos_run_ticks(3U);
    ASSERT_EQ(high_ctx.steps, 3U, "high ran 3 consecutive ticks");
    ASSERT_EQ(t_high->state, RTOS_TASK_TERMINATED, "high terminated");
    ASSERT_EQ(low_ctx.steps, 1U, "low stayed preempted while high ran");

    /* Now LOW resumes and finishes remaining 2 ticks */
    rtos_run_ticks(2U);
    ASSERT_EQ(low_ctx.steps, 3U, "low finished remaining ticks");
    ASSERT_EQ(t_low->state, RTOS_TASK_TERMINATED, "low terminated");
}

/* -------------------------------------------------------------------------
 * Test 2: Round-Robin Time-Slicing for Equal Priorities
 * ------------------------------------------------------------------------- */
static uint8_t g_rr_log[12];
static uint32_t g_rr_idx = 0U;

static void task_rr_logger(rtos_tcb_t *self, void *arg) {
    (void)arg;
    if (g_rr_idx < 12U) {
        g_rr_log[g_rr_idx++] = self->id;
    }
}

static void test_round_robin_timeslice(void) {
    printf("Test 2: Round-robin time-slicing...\n");
    rtos_init();
    ASSERT_EQ(rtos_set_time_slice(2U), RTOS_OK, "set time slice 2");
    g_rr_idx = 0U;

    rtos_tcb_t *ta = NULL;
    rtos_tcb_t *tb = NULL;
    ASSERT_EQ(rtos_task_create("A", 3U, task_rr_logger, NULL, &ta), RTOS_OK, "create A");
    ASSERT_EQ(rtos_task_create("B", 3U, task_rr_logger, NULL, &tb), RTOS_OK, "create B");

    rtos_run_ticks(8U);
    /* Expected pattern with slice=2: A, A, B, B, A, A, B, B */
    ASSERT_EQ(g_rr_log[0], ta->id, "tick 1 A");
    ASSERT_EQ(g_rr_log[1], ta->id, "tick 2 A");
    ASSERT_EQ(g_rr_log[2], tb->id, "tick 3 B");
    ASSERT_EQ(g_rr_log[3], tb->id, "tick 4 B");
    ASSERT_EQ(g_rr_log[4], ta->id, "tick 5 A");
    ASSERT_EQ(g_rr_log[5], ta->id, "tick 6 A");
    ASSERT_EQ(g_rr_log[6], tb->id, "tick 7 B");
    ASSERT_EQ(g_rr_log[7], tb->id, "tick 8 B");
}

/* -------------------------------------------------------------------------
 * Test 3: Delay & uint32_t Tick Wrap-Around Safety
 * ------------------------------------------------------------------------- */
static uint32_t g_delay_wake_tick = 0U;
static uint32_t g_delay_runs      = 0U;

static void task_delay_once(rtos_tcb_t *self, void *arg) {
    (void)arg;
    g_delay_runs++;
    if (g_delay_runs == 1U) {
        rtos_task_delay(self, 5U);
    } else {
        g_delay_wake_tick = rtos_get_tick();
        rtos_task_terminate(self);
    }
}

static void test_delay_and_tick_wraparound(void) {
    printf("Test 3: Delay & uint32_t tick wrap-around...\n");
    rtos_init();
    g_delay_wake_tick = 0U;
    g_delay_runs      = 0U;

    /* Start 2 ticks before UINT32_MAX overflow */
    rtos_set_tick_for_test(UINT32_MAX - 2U);
    ASSERT_EQ(rtos_task_create("DELAY", 4U, task_delay_once, NULL, NULL), RTOS_OK, "create delay task");

    /* Tick 1: now = UINT32_MAX - 1, delays 5 ticks -> wake_tick = 3 */
    rtos_run_ticks(1U);
    ASSERT_EQ(g_delay_runs, 1U, "ran once before delay");

    /* Next 4 ticks: idle runs */
    rtos_run_ticks(4U);
    ASSERT_EQ(g_delay_runs, 1U, "still sleeping across overflow");

    /* Tick 6: now = 3 -> wakes up and runs */
    rtos_run_ticks(1U);
    ASSERT_EQ(g_delay_runs, 2U, "woke up cleanly after uint32 wrap-around");
    ASSERT_EQ(g_delay_wake_tick, 3U, "exact wake tick across wrap-around");
}

/* -------------------------------------------------------------------------
 * Test 4: Priority Inversion (PI OFF) vs Priority Inheritance (PI ON)
 * ------------------------------------------------------------------------- */
typedef struct {
    rtos_mutex_t *mtx;
    uint32_t      phase;
    uint32_t      work_left;
    rtos_tick_t   done_tick;
    bool          has_lock;
} pi_ctx_t;

static void task_pi_low(rtos_tcb_t *self, void *arg) {
    pi_ctx_t *ctx = (pi_ctx_t *)arg;
    if (!ctx->has_lock) {
        if (rtos_mutex_lock(ctx->mtx, RTOS_WAIT_FOREVER) == RTOS_OK) {
            ctx->has_lock = true;
        }
        return;
    }
    if (ctx->work_left > 0U) {
        ctx->work_left--;
    }
    if (ctx->work_left == 0U) {
        rtos_mutex_unlock(ctx->mtx);
        ctx->has_lock  = false;
        ctx->done_tick = rtos_get_tick();
        rtos_task_terminate(self);
    }
}

static void task_pi_med(rtos_tcb_t *self, void *arg) {
    pi_ctx_t *ctx = (pi_ctx_t *)arg;
    if (ctx->phase == 0U) {
        ctx->phase = 1U;
        rtos_task_delay(self, 3U); /* Tick 2 -> wakes at tick 5 */
        return;
    }
    if (ctx->work_left > 0U) {
        ctx->work_left--;
    }
    if (ctx->work_left == 0U) {
        ctx->done_tick = rtos_get_tick();
        rtos_task_terminate(self);
    }
}

static void task_pi_high(rtos_tcb_t *self, void *arg) {
    pi_ctx_t *ctx = (pi_ctx_t *)arg;
    if (ctx->phase == 0U) {
        ctx->phase = 1U;
        rtos_task_delay(self, 3U); /* Tick 1 -> wakes at tick 4 after LOW locks mutex on tick 3 */
        return;
    }
    if (ctx->phase == 1U) {
        rtos_status_t st = rtos_mutex_lock(ctx->mtx, RTOS_WAIT_FOREVER);
        ctx->phase       = 2U;
        if (st != RTOS_OK) {
            return; /* Blocked; will resume with ownership */
        }
    }
    /* Now holds mutex */
    rtos_mutex_unlock(ctx->mtx);
    ctx->done_tick = rtos_get_tick();
    rtos_task_terminate(self);
}

static rtos_tick_t run_pi_scenario(bool enable_pi, rtos_prio_t *observed_boosted_prio) {
    rtos_init();
    rtos_mutex_t bus_mtx;
    rtos_mutex_init(&bus_mtx, enable_pi);

    pi_ctx_t low_ctx  = {&bus_mtx, 0U, 3U, 0U, false};
    pi_ctx_t med_ctx  = {NULL,     0U, 6U, 0U, false};
    pi_ctx_t high_ctx = {&bus_mtx, 0U, 0U, 0U, false};

    rtos_tcb_t *t_low = NULL;
    rtos_task_create("HIGH", 6U, task_pi_high, &high_ctx, NULL);
    rtos_task_create("MED",  4U, task_pi_med,  &med_ctx,  NULL);
    rtos_task_create("LOW",  2U, task_pi_low,  &low_ctx,  &t_low);

    *observed_boosted_prio = 0U;
    for (uint32_t i = 0U; i < 20U; ++i) {
        rtos_tick();
        if (t_low->effective_priority > *observed_boosted_prio) {
            *observed_boosted_prio = t_low->effective_priority;
        }
    }
    return high_ctx.done_tick;
}

static void test_priority_inheritance(void) {
    printf("Test 4: Priority inversion vs priority inheritance...\n");
    rtos_prio_t max_prio_no_pi = 0U;
    rtos_prio_t max_prio_pi    = 0U;

    rtos_tick_t done_no_pi = run_pi_scenario(false, &max_prio_no_pi);
    rtos_tick_t done_pi    = run_pi_scenario(true,  &max_prio_pi);

    ASSERT_EQ(max_prio_no_pi, 2U, "without PI, LOW stays at prio 2");
    ASSERT_EQ(max_prio_pi,    6U, "with PI, LOW boosted to HIGH prio 6");
    ASSERT_TRUE(done_pi > 0U && done_no_pi > 0U, "both scenarios completed");
    ASSERT_TRUE(done_pi < done_no_pi,
                "with PI enabled, HIGH finishes strictly earlier (avoids MED starvation)");
}

/* -------------------------------------------------------------------------
 * Test 5: Mutex Ownership Enforcement & Deadlock Guard
 * ------------------------------------------------------------------------- */
typedef struct {
    rtos_mutex_t *mtx;
    rtos_status_t double_lock_res;
    rtos_status_t thief_unlock_res;
} ownership_ctx_t;

static void task_owner(rtos_tcb_t *self, void *arg) {
    ownership_ctx_t *ctx = (ownership_ctx_t *)arg;
    rtos_mutex_lock(ctx->mtx, RTOS_NO_WAIT);
    ctx->double_lock_res = rtos_mutex_lock(ctx->mtx, RTOS_NO_WAIT);
    rtos_task_delay(self, 5U);
}

static void task_thief(rtos_tcb_t *self, void *arg) {
    ownership_ctx_t *ctx  = (ownership_ctx_t *)arg;
    ctx->thief_unlock_res = rtos_mutex_unlock(ctx->mtx);
    rtos_task_terminate(self);
}

static void test_mutex_ownership(void) {
    printf("Test 5: Mutex ownership & deadlock guard...\n");
    rtos_init();
    rtos_mutex_t    m;
    ownership_ctx_t ctx = {&m, RTOS_OK, RTOS_OK};
    rtos_mutex_init(&m, true);

    rtos_task_create("OWNER", 5U, task_owner, &ctx, NULL);
    rtos_task_create("THIEF", 3U, task_thief, &ctx, NULL);

    rtos_run_ticks(3U);
    ASSERT_EQ(ctx.double_lock_res,  RTOS_ERR_DEADLOCK,  "self re-lock returns DEADLOCK");
    ASSERT_EQ(ctx.thief_unlock_res, RTOS_ERR_OWNERSHIP, "non-owner unlock rejected");
}

/* -------------------------------------------------------------------------
 * Test 6: Counting Semaphore + Timeout
 * ------------------------------------------------------------------------- */
typedef struct {
    rtos_sem_t   *sem;
    uint32_t      phase;
    rtos_status_t wake_status;
} sem_ctx_t;

static void task_sem_waiter(rtos_tcb_t *self, void *arg) {
    sem_ctx_t *ctx = (sem_ctx_t *)arg;
    if (ctx->phase == 0U) {
        ctx->phase = 1U;
        rtos_sem_take(ctx->sem, 3U);
        return;
    }
    ctx->wake_status = self->wait_result;
    rtos_task_terminate(self);
}

static void test_semaphore_and_timeout(void) {
    printf("Test 6: Counting semaphore & timeout...\n");
    rtos_init();
    rtos_sem_t s;
    ASSERT_EQ(rtos_sem_init(&s, 0U, 2U), RTOS_OK, "sem init");

    sem_ctx_t ctx = {&s, 0U, RTOS_OK};
    rtos_task_create("WAITER", 4U, task_sem_waiter, &ctx, NULL);

    /* Let it time out after 3 ticks */
    rtos_run_ticks(5U);
    ASSERT_EQ(ctx.wake_status, RTOS_ERR_TIMEOUT, "waiter timed out cleanly");

    /* Now test give -> take */
    ASSERT_EQ(rtos_sem_give(&s), RTOS_OK, "sem give 1");
    ASSERT_EQ(rtos_sem_give(&s), RTOS_OK, "sem give 2");
    ASSERT_EQ(rtos_sem_give(&s), RTOS_ERR_FULL, "sem max count enforced");
    ASSERT_EQ(rtos_sem_get_count(&s), 2U, "sem count == 2");
}

/* -------------------------------------------------------------------------
 * Test 7: Static Message Queue (Producer/Consumer + Blocking)
 * ------------------------------------------------------------------------- */
typedef struct {
    rtos_queue_t *q;
    uint32_t      sent;
    uint32_t      received[4];
    uint32_t      recv_count;
} q_ctx_t;

static void task_q_consumer(rtos_tcb_t *self, void *arg) {
    q_ctx_t *ctx = (q_ctx_t *)arg;
    uint32_t val = 0U;
    if (rtos_queue_recv(ctx->q, &val, RTOS_WAIT_FOREVER) == RTOS_OK) {
        ctx->received[ctx->recv_count++] = val;
        if (ctx->recv_count >= 4U) {
            rtos_task_terminate(self);
        }
    }
}

static void task_q_producer(rtos_tcb_t *self, void *arg) {
    q_ctx_t *ctx = (q_ctx_t *)arg;
    uint32_t val = (ctx->sent + 1U) * 10U;
    if (rtos_queue_send(ctx->q, &val, RTOS_WAIT_FOREVER) == RTOS_OK) {
        ctx->sent++;
        if (ctx->sent >= 4U) {
            rtos_task_terminate(self);
        }
    }
}

static void test_message_queue(void) {
    printf("Test 7: Static message queue (FIFO + blocking)...\n");
    rtos_init();
    uint32_t     storage[2];
    rtos_queue_t q;
    ASSERT_EQ(rtos_queue_init(&q, storage, sizeof(uint32_t), 2U), RTOS_OK, "queue init");

    q_ctx_t ctx;
    memset(&ctx, 0, sizeof(ctx));
    ctx.q = &q;

    /* Consumer has higher prio -> blocks on empty queue, producer wakes it */
    rtos_task_create("CONS", 5U, task_q_consumer, &ctx, NULL);
    rtos_task_create("PROD", 3U, task_q_producer, &ctx, NULL);

    rtos_run_ticks(20U);
    ASSERT_EQ(ctx.recv_count, 4U, "received all 4 items");
    ASSERT_EQ(ctx.received[0], 10U, "item 0 == 10");
    ASSERT_EQ(ctx.received[1], 20U, "item 1 == 20");
    ASSERT_EQ(ctx.received[2], 30U, "item 2 == 30");
    ASSERT_EQ(ctx.received[3], 40U, "item 3 == 40");
    ASSERT_TRUE(rtos_queue_is_empty(&q), "queue empty at end");
}

/* -------------------------------------------------------------------------
 * Test 8: Software Timers (One-Shot & Periodic) + Telemetry
 * ------------------------------------------------------------------------- */
static void timer_cb_inc(rtos_timer_t *timer, void *arg) {
    (void)timer;
    uint32_t *counter = (uint32_t *)arg;
    (*counter)++;
}

static void test_software_timers(void) {
    printf("Test 8: Software timers (one-shot & periodic)...\n");
    rtos_init();

    uint32_t     oneshot_hits  = 0U;
    uint32_t     periodic_hits = 0U;
    rtos_timer_t t_one;
    rtos_timer_t t_per;

    ASSERT_EQ(rtos_timer_create(&t_one, RTOS_TIMER_ONESHOT,  3U, timer_cb_inc, &oneshot_hits),  RTOS_OK, "create oneshot");
    ASSERT_EQ(rtos_timer_create(&t_per, RTOS_TIMER_PERIODIC, 4U, timer_cb_inc, &periodic_hits), RTOS_OK, "create periodic");
    ASSERT_EQ(rtos_timer_start(&t_one), RTOS_OK, "start oneshot");
    ASSERT_EQ(rtos_timer_start(&t_per), RTOS_OK, "start periodic");

    rtos_run_ticks(12U);
    ASSERT_EQ(oneshot_hits,  1U, "oneshot fired exactly once");
    ASSERT_EQ(periodic_hits, 3U, "periodic fired at ticks 4, 8, 12");

    ASSERT_EQ(rtos_timer_stop(&t_per), RTOS_OK, "stop periodic");
    rtos_run_ticks(8U);
    ASSERT_EQ(periodic_hits, 3U, "stopped periodic did not fire again");

    rtos_stats_t stats;
    rtos_get_stats(&stats);
    ASSERT_EQ(stats.current_tick, 20U, "20 ticks elapsed");
    ASSERT_EQ(stats.idle_ticks,   20U, "all 20 ticks ran idle task");
}

/* -------------------------------------------------------------------------
 * Test 9: Nestable Port Critical-Section Hooks & Semaphore Locking
 * ------------------------------------------------------------------------- */
typedef struct {
    uint32_t hw_lock_calls;
    uint32_t hw_unlock_calls;
    bool     locked;
} crit_mock_t;

static void mock_crit_enter(void *ctx) {
    crit_mock_t *m = (crit_mock_t *)ctx;
    m->hw_lock_calls++;
    m->locked = true;
}

static void mock_crit_exit(void *ctx) {
    crit_mock_t *m = (crit_mock_t *)ctx;
    m->hw_unlock_calls++;
    m->locked = false;
}

static void test_critical_section_hooks(void) {
    printf("Test 9: Nestable port critical-section hooks & semaphore locking...\n");
    rtos_init();

    crit_mock_t mock;
    memset(&mock, 0, sizeof(mock));
    rtos_port_set_critical_hooks(mock_crit_enter, mock_crit_exit, &mock);

    /* Nested enter/exit must only call hardware lock on 0->1 and unlock on 1->0 */
    rtos_enter_critical();
    rtos_enter_critical();
    ASSERT_EQ(rtos_get_critical_nesting(), 2U, "critical nesting == 2");
    ASSERT_EQ(mock.hw_lock_calls, 1U, "hardware lock called once on 0->1");
    ASSERT_TRUE(mock.locked, "interrupts masked while nested");

    rtos_exit_critical();
    ASSERT_EQ(rtos_get_critical_nesting(), 1U, "critical nesting == 1 after first exit");
    ASSERT_EQ(mock.hw_unlock_calls, 0U, "hardware unlock deferred until depth 0");
    ASSERT_TRUE(mock.locked, "still locked at depth 1");

    rtos_exit_critical();
    ASSERT_EQ(rtos_get_critical_nesting(), 0U, "critical nesting == 0");
    ASSERT_EQ(mock.hw_unlock_calls, 1U, "hardware unlock called on 1->0");
    ASSERT_TRUE(!mock.locked, "unlocked at depth 0");

    /* Semaphore give & count query must bracket shared state cleanly */
    rtos_sem_t sem;
    ASSERT_EQ(rtos_sem_init(&sem, 0U, 2U), RTOS_OK, "sem init");
    uint32_t locks_before = mock.hw_lock_calls;
    ASSERT_EQ(rtos_sem_give(&sem), RTOS_OK, "sem give succeeds under critical hook");
    ASSERT_EQ(rtos_sem_get_count(&sem), 1U, "sem count == 1 under critical hook");
    ASSERT_TRUE(mock.hw_lock_calls > locks_before, "semaphore acquired critical section");
    ASSERT_EQ(mock.hw_lock_calls, mock.hw_unlock_calls, "critical enter/exit strictly balanced");
    ASSERT_EQ(rtos_get_critical_nesting(), 0U, "nesting returns to 0 after semaphore calls");
}

int main(void) {
    printf("=== pico-rtos Unit Test Suite ===\n");
    test_priority_preemption();
    test_round_robin_timeslice();
    test_delay_and_tick_wraparound();
    test_priority_inheritance();
    test_mutex_ownership();
    test_semaphore_and_timeout();
    test_message_queue();
    test_software_timers();
    test_critical_section_hooks();

    printf("\nResults: %u assertions run, %u failed.\n", g_tests_run, g_tests_failed);
    return (g_tests_failed == 0U) ? EXIT_SUCCESS : EXIT_FAILURE;
}
