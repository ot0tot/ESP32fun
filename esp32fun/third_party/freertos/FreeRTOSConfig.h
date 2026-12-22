/* SPDX-License-Identifier: MIT
 * ESP32fun FreeRTOS configuration: single core, preemptive, 1 kHz tick,
 * static allocation only (no heap). A project may provide
 * fun_freertos_config.h to change the values guarded by #ifndef below. */
#ifndef FREERTOS_CONFIG_H
#define FREERTOS_CONFIG_H
#if defined(__has_include)
#if __has_include("fun_freertos_config.h")
#include "fun_freertos_config.h"
#endif
#endif
#include <stdint.h>
#define configUSE_PREEMPTION 1
#define configUSE_PORT_OPTIMISED_TASK_SELECTION 0
#define configUSE_TICKLESS_IDLE 0
#define configCPU_CLOCK_HZ 0 /* unused by this port */
#ifndef configTICK_RATE_HZ
#define configTICK_RATE_HZ 1000
#endif
#ifndef configMAX_PRIORITIES
#define configMAX_PRIORITIES 8
#endif
#ifndef configMINIMAL_STACK_SIZE
#if defined(__XTENSA__)
#define configMINIMAL_STACK_SIZE 384 /* words: full window/optional-state frame */
#else
#define configMINIMAL_STACK_SIZE 256 /* words */
#endif
#endif
#define configMAX_TASK_NAME_LEN 12
#define configTICK_TYPE_WIDTH_IN_BITS TICK_TYPE_WIDTH_32_BITS
#define configIDLE_SHOULD_YIELD 1
#define configUSE_TASK_NOTIFICATIONS 1
#define configTASK_NOTIFICATION_ARRAY_ENTRIES 2
#define configUSE_MUTEXES 1
#define configUSE_RECURSIVE_MUTEXES 1
#define configUSE_COUNTING_SEMAPHORES 1
#define configQUEUE_REGISTRY_SIZE 0
#define configUSE_QUEUE_SETS 0
#define configUSE_TIME_SLICING 1
#define configUSE_NEWLIB_REENTRANT 0
#define configENABLE_BACKWARD_COMPATIBILITY 0
#define configNUM_THREAD_LOCAL_STORAGE_POINTERS 0
#define configUSE_MINI_LIST_ITEM 1
#define configSTACK_DEPTH_TYPE uint32_t
#define configMESSAGE_BUFFER_LENGTH_TYPE uint32_t
#define configHEAP_CLEAR_MEMORY_ON_FREE 0
#define configUSE_APPLICATION_TASK_TAG 0
#define configNUMBER_OF_CORES 1
/* No heap: every object is caller-owned. */
#define configSUPPORT_STATIC_ALLOCATION 1
#define configSUPPORT_DYNAMIC_ALLOCATION 0
#define configKERNEL_PROVIDED_STATIC_MEMORY 0
#define configUSE_IDLE_HOOK 1
#define configUSE_TICK_HOOK 0
#define configCHECK_FOR_STACK_OVERFLOW 2
#define configUSE_MALLOC_FAILED_HOOK 0
#define configUSE_DAEMON_TASK_STARTUP_HOOK 0
#define configUSE_SB_COMPLETED_CALLBACK 0
#define configGENERATE_RUN_TIME_STATS 0
#define configUSE_TRACE_FACILITY 1
#define configUSE_STATS_FORMATTING_FUNCTIONS 0
#ifndef configUSE_TIMERS
#define configUSE_TIMERS 1
#endif
#ifndef configTIMER_TASK_PRIORITY
#define configTIMER_TASK_PRIORITY (configMAX_PRIORITIES - 1)
#endif
#define configTIMER_QUEUE_LENGTH 8
#ifndef configTIMER_TASK_STACK_DEPTH
#if defined(__XTENSA__)
#define configTIMER_TASK_STACK_DEPTH 384
#else
#define configTIMER_TASK_STACK_DEPTH 256
#endif
#endif
#define configUSE_EVENT_GROUPS 1
#define configUSE_STREAM_BUFFERS 1
#define INCLUDE_vTaskPrioritySet 1
#define INCLUDE_uxTaskPriorityGet 1
#define INCLUDE_vTaskDelete 1
#define INCLUDE_vTaskSuspend 1
#define INCLUDE_xResumeFromISR 1
#define INCLUDE_vTaskDelayUntil 1
#define INCLUDE_vTaskDelay 1
#define INCLUDE_xTaskGetSchedulerState 1
#define INCLUDE_xTaskGetCurrentTaskHandle 1
#define INCLUDE_uxTaskGetStackHighWaterMark 1
#define INCLUDE_xTaskGetIdleTaskHandle 1
#define INCLUDE_eTaskGetState 1
#define INCLUDE_xTimerPendFunctionCall configUSE_TIMERS
#define INCLUDE_xTaskAbortDelay 1
#define INCLUDE_xTaskGetHandle 0
#define INCLUDE_xSemaphoreGetMutexHolder 1
/* Assertions are counted and, unless the application asks to continue, stop
 * the system with interrupts masked (see fun_rtos_assert_failed). */
void fun_rtos_assert_failed(const char *file, int line);
#define configASSERT(x) do { if (!(x)) fun_rtos_assert_failed(__FILE__, __LINE__); } while (0)
/* Switch accounting for the statistics API and the context-check examples. */
extern volatile uint32_t fun_rtos_switches_low, fun_rtos_switches_high;
#define traceTASK_SWITCHED_IN() do { if (++fun_rtos_switches_low == 0) ++fun_rtos_switches_high; } while (0)
#endif
