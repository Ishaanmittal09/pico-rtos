# pico-rtos

A clean, zero-`malloc`, deterministic **Mini-RTOS Kernel Core** written in portable C11. Built from scratch to implement and verify the foundational internals of real-time operating systems (like FreeRTOS and Zephyr): O(1) priority bitmap scheduling, round-robin time-slicing, mutexes with **Priority Inheritance**, semaphores, static message queues, software timers, and kernel execution tracing.

---

## Architecture

```text
                       +-----------------------------------+
                       |        Deterministic Tick         |
                       |   (wrap-around-safe uint32_t)     |
                       +-----------------+-----------------+
                                         |
            +----------------------------+----------------------------+
            v                            v                            v
+-----------------------+   +-------------------------+   +-----------------------+
|   O(1) Priority       |   |  Sync & IPC Primitives  |   |   Software Timers     |
|   Bitmap Scheduler    |   |  - Mutex (PI + Owner)   |   |  - One-shot           |
|  - 32-bit ready mask  |   |  - Counting/Binary Sem  |   |  - Periodic           |
|  - Per-prio FIFO      |   |  - Static Msg Queue     |   +-----------------------+
|  - Round-robin slice  |   |  - Prio-ordered waiters |
+-----------+-----------+   +-------------------------+
            |
            v
+-----------------------+
|  Static TCB Pool &    |
|  Execution Trace Buf  |
|  (Zero malloc/free)   |
+-----------------------+
```

## Features
- **Zero Dynamic Allocation:** All Task Control Blocks (TCBs), ready queues, timer tables, and trace buffers live in static fixed-size pools.
- **O(1) Priority Preemptive Scheduler:** Uses a 32-bit `ready_bitmap` (`__builtin_clz` with portable fallback) and intrusive doubly-linked FIFO ready lists per priority level.
- **Round-Robin Time-Slicing:** Equal-priority tasks rotate deterministically after a configurable tick quantum.
- **Mutex with Priority Inheritance:** Dynamically boosts a lower-priority mutex owner when a higher-priority task blocks on it, enforces strict ownership (`RTOS_ERR_OWNERSHIP`), guards against self-deadlock (`RTOS_ERR_DEADLOCK`), and accurately recomputes effective priority across multiple held mutexes on unlock.
- **Semaphores & Static Message Queues:** Priority-ordered wait queues with blocking timeouts (`RTOS_NO_WAIT`, bounded ticks, or `RTOS_WAIT_FOREVER`).
- **Wrap-Around-Safe Time Arithmetic:** All delays, timeouts, and software timers use signed delta comparison `(int32_t)(now - target) >= 0`, verified directly across the `UINT32_MAX -> 0` overflow boundary.
- **Built-in Telemetry & Trace Buffer:** Tracks context switches, idle ticks, per-task execution counts, and renders ASCII Gantt timelines.

---

## Mars Pathfinder Priority Inversion Demo

The included `mars_pathfinder_demo` reproduces the classic 1997 Mars Pathfinder priority inversion bug and proves how **Priority Inheritance** resolves it:

```text
=== Scenario A: Priority Inheritance DISABLED (Bug) ===
Tick :  1  2  3  4  5  6  7  8  9 10 11 12 13 14 15 16
-------------------------------------------------------
HIGH :  #  .  .  #  .  .  .  .  .  .  .  .  .  #  .  .
MED  :  .  #  .  .  #  #  #  #  #  #  .  .  .  .  .  .
LOW  :  .  .  #  .  .  .  .  .  .  .  #  #  #  .  .  .
IDLE :  .  .  .  .  .  .  .  .  .  .  .  .  .  .  #  #
HIGH finished at tick 14 (deadline = tick 9) -> DEADLINE MISSED (Priority Inversion!)

=== Scenario B: Priority Inheritance ENABLED ===
Tick :  1  2  3  4  5  6  7  8  9 10 11 12 13 14 15 16
-------------------------------------------------------
HIGH :  #  .  .  #  .  .  .  #  .  .  .  .  .  .  .  .
MED  :  .  #  .  .  .  .  .  .  #  #  #  #  #  #  .  .
LOW  :  .  .  #  .  *  *  *  .  .  .  .  .  .  .  .  .
IDLE :  .  .  .  .  .  .  .  .  .  .  .  .  .  .  #  #
HIGH finished at tick 8 (deadline = tick 9) -> DEADLINE MET
```
*Legend: `#` = running at base priority, `*` = running with inherited priority, `.` = waiting/idle.*

---

## Build & Verify

Compiled with strict flags: `-std=c11 -Wall -Wextra -Werror -Wpedantic -Wconversion -Wshadow`.

```bash
# Run self-checking unit test suite (53 assertions across 8 test groups)
make test

# Run with AddressSanitizer + UndefinedBehaviorSanitizer
make asan

# Run the Mars Pathfinder Priority Inversion ASCII Gantt demo
make demo
```

## Project Layout

```text
pico-rtos/
├── include/
│   ├── pico_rtos.h          # Umbrella header
│   ├── rtos_config.h        # Static pool sizes & tick defaults
│   ├── rtos_types.h         # TCB, status codes, wrap-around tick math
│   ├── rtos_kernel.h        # Scheduler, task lifecycle, trace & stats API
│   ├── rtos_mutex.h         # Mutex + Priority Inheritance API
│   ├── rtos_sem.h           # Counting & binary semaphore API
│   ├── rtos_queue.h         # Static FIFO message queue API
│   └── rtos_timer.h         # One-shot & periodic software timers API
├── src/
│   ├── rtos_kernel.c        # O(1) priority bitmap scheduler & tick engine
│   ├── rtos_mutex.c         # Priority inheritance & multi-mutex restoration
│   ├── rtos_sem.c           # Priority-ordered semaphore wait queues
│   ├── rtos_queue.c         # Zero-malloc circular byte-buffer message queue
│   └── rtos_timer.c         # Software timer management
├── tests/
│   └── test_pico_rtos.c     # 53-assertion self-checking test suite
├── examples/
│   └── mars_pathfinder_demo.c
├── .github/workflows/ci.yml # Automated GCC + ASan/UBSan CI
└── Makefile
```
