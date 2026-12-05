#ifndef PICO_RTOS_CONFIG_H
#define PICO_RTOS_CONFIG_H

/* Maximum number of user tasks (excluding the built-in Idle task). */
#ifndef RTOS_MAX_TASKS
#define RTOS_MAX_TASKS 16U
#endif

/* Number of priority levels: 0 (Idle/lowest) .. (RTOS_MAX_PRIORITIES - 1) (highest). */
#ifndef RTOS_MAX_PRIORITIES
#define RTOS_MAX_PRIORITIES 8U
#endif

/* Default round-robin time slice (in ticks) for equal-priority tasks. */
#ifndef RTOS_DEFAULT_TIME_SLICE
#define RTOS_DEFAULT_TIME_SLICE 2U
#endif

/* Maximum number of software timers registered with the kernel. */
#ifndef RTOS_MAX_TIMERS
#define RTOS_MAX_TIMERS 16U
#endif

/* Size of the circular kernel execution trace buffer (power of 2). */
#ifndef RTOS_TRACE_CAPACITY
#define RTOS_TRACE_CAPACITY 256U
#endif

#endif /* PICO_RTOS_CONFIG_H */
