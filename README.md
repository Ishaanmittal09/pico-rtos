# pico-rtos

[![CI](https://github.com/Ishaanmittal09/pico-rtos/actions/workflows/ci.yml/badge.svg)](https://github.com/Ishaanmittal09/pico-rtos/actions/workflows/ci.yml)
[![License: MIT](https://img.shields.io/badge/License-MIT-blue.svg)](LICENSE)

A clean, zero-`malloc`, deterministic **host-side RTOS kernel & scheduler model** written in portable C11. Built from scratch to implement and verify the core scheduling and synchronization algorithms of real-time operating systems (like FreeRTOS and Zephyr): O(1) priority bitmap scheduling, round-robin time-slicing, mutexes with **Priority Inheritance**, semaphores with nestable port critical-section hooks, static message queues, software timers, and kernel execution tracing.

> **Scope note:** `pico-rtos` is a portable **host-side kernel model** where task step callbacks execute deterministically from `rtos_tick()` — it does **not** include an MCU assembly context switcher (e.g., Cortex-M `PendSV`/stack frame saving) or hardware timer driver. Interrupt-masking protection is exposed via nestable port hooks (`rtos_port_set_critical_hooks()`).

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
- **Semaphores & Static Message Queues:** Priority-ordered wait queues with blocking timeouts (`RTOS_NO_WAIT`, bounded ticks, or `RTOS_WAIT_FOREVER`). Shared semaphore operations bracket state transitions with nestable port critical-section hooks (`rtos_enter_critical()` / `rtos_exit_critical()`).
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
# Run self-checking unit test suite (68 assertions across 9 test groups)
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
│   ├── rtos_kernel.h        # Scheduler, critical-section hooks, trace & stats API
│   ├── rtos_mutex.h         # Mutex + Priority Inheritance API
│   ├── rtos_sem.h           # Counting & binary semaphore API
│   ├── rtos_queue.h         # Static FIFO message queue API
│   └── rtos_timer.h         # One-shot & periodic software timers API
├── src/
│   ├── rtos_kernel.c        # O(1) priority bitmap scheduler, critical hooks & tick engine
│   ├── rtos_mutex.c         # Priority inheritance & multi-mutex restoration
│   ├── rtos_sem.c           # Priority-ordered semaphore wait queues (critical-section guarded)
│   ├── rtos_queue.c         # Zero-malloc circular byte-buffer message queue
│   └── rtos_timer.c         # Software timer management
├── tests/
│   └── test_pico_rtos.c     # 68-assertion self-checking test suite
├── examples/
│   └── mars_pathfinder_demo.c
├── .github/workflows/ci.yml # Automated GCC + ASan/UBSan CI
├── LICENSE                  # MIT License
└── Makefile
```

---

## License

Licensed under the [MIT License](LICENSE).
