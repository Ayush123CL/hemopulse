/*
 * HemoPulse — FreeRTOS Kernel V11.3.0 Configuration
 * Target: ARM Cortex-M4 on QEMU mps2-an386 (portable/GCC/ARM_CM3/port.c)
 *
 * Enforces all hard constraints from AGENTS.md and docs/CONTRACT.md:
 *   - Zero floating-point / soft-ABI (-mfloat-abi=soft, ARM_CM3 port)
 *   - Static allocation only (no heap_x.c, no dynamic memory)
 *   - Strict 3-task priority hierarchy, no time slicing, no mutexes
 *   - 8 measured NVIC priority bits on QEMU mps2-an386
 *
 * Do not modify without explicit team approval.
 */

#ifndef FREERTOS_CONFIG_H
#define FREERTOS_CONFIG_H

#ifndef __ASSEMBLER__
    #include <stdint.h>

    #ifdef __cplusplus
        extern "C" {
    #endif

    /* Application fatal handler invoked by configASSERT(). */
    void app_fatal( const char * file, int line );

    #ifdef __cplusplus
        }
    #endif
#endif /* __ASSEMBLER__ */

/*-----------------------------------------------------------
 * Clock and tick configuration (QEMU mps2-an386)
 *
 * SysTick/CPU clock is assumed 25 MHz — calibrate on Day 1 before
 * relying on it for wall-clock timing. Keep 80 MHz strictly in
 * CORE_HZ_MODEL inside the cycle model, never here.
 *----------------------------------------------------------*/
#define configCPU_CLOCK_HZ                        ( ( uint32_t ) 25000000UL )
#define configSYSTICK_CLOCK_HZ                    configCPU_CLOCK_HZ
#define configTICK_RATE_HZ                        ( ( TickType_t ) 1000U )
#define configTICK_TYPE_WIDTH_IN_BITS             TICK_TYPE_WIDTH_32_BITS

/*-----------------------------------------------------------
 * Scheduler & 3-task priority hierarchy
 *
 * Priority 3: Pulse_ISR_Task   (Layer 1 — acquisition)
 * Priority 2: Classify_Task    (Layer 2 — Q16.16 classification)
 * Priority 1: Telemetry_Task   (Layer 3 — telemetry & UART)
 * Priority 0: Idle Task        (vApplicationIdleHook)
 *----------------------------------------------------------*/
#define configUSE_PREEMPTION                      1
#define configUSE_PORT_OPTIMISED_TASK_SELECTION   1
#define configUSE_TICKLESS_IDLE                   0
#define configUSE_TIME_SLICING                    0
#define configMAX_PRIORITIES                      ( 4 )
#define configMINIMAL_STACK_SIZE                  ( ( uint16_t ) 128U )
#define configMAX_TASK_NAME_LEN                   ( 16 )
#define configIDLE_SHOULD_YIELD                   0
#define configUSE_TASK_NOTIFICATIONS              1
#define configTASK_NOTIFICATION_ARRAY_ENTRIES     1
#define configUSE_QUEUE_SETS                      0
#define configQUEUE_REGISTRY_SIZE                 0

/*-----------------------------------------------------------
 * Memory allocation: static only (no heap_x.c)
 *----------------------------------------------------------*/
#define configSUPPORT_STATIC_ALLOCATION           1
#define configSUPPORT_DYNAMIC_ALLOCATION          0
#define configKERNEL_PROVIDED_STATIC_MEMORY       0
#define configUSE_MALLOC_FAILED_HOOK              0

/*-----------------------------------------------------------
 * Synchronization primitives: no mutexes (no priority inversion)
 *----------------------------------------------------------*/
#define configUSE_MUTEXES                         0
#define configUSE_RECURSIVE_MUTEXES               0
#define configUSE_COUNTING_SEMAPHORES             0
#define configUSE_EVENT_GROUPS                    0
#define configUSE_STREAM_BUFFERS                  0

/*-----------------------------------------------------------
 * Software timers & co-routines: disabled
 *----------------------------------------------------------*/
#define configUSE_TIMERS                          0
#define configUSE_CO_ROUTINES                     0

/*-----------------------------------------------------------
 * Hooks, overflow checking & diagnostics
 *----------------------------------------------------------*/
#define configUSE_IDLE_HOOK                       1
#define configUSE_TICK_HOOK                       0
#define configCHECK_FOR_STACK_OVERFLOW            2
#define configUSE_TRACE_FACILITY                  0
#define configUSE_STATS_FORMATTING_FUNCTIONS      0
#define configGENERATE_RUN_TIME_STATS             0
#define configUSE_NEWLIB_REENTRANT                0
#define configUSE_PICOLIBC_TLS                    0
#define configUSE_APPLICATION_TASK_TAG            0
#define configUSE_DAEMON_TASK_STARTUP_HOOK        0
#define configUSE_SB_COMPLETED_CALLBACK           0
#define configRECORD_STACK_HIGH_ADDRESS           0

/*-----------------------------------------------------------
 * Architecture feature flags (no FPU / MPU / TrustZone)
 *----------------------------------------------------------*/
#define configENABLE_FPU                          0
#define configENABLE_MPU                          0
#define configENABLE_TRUSTZONE                    0

/*-----------------------------------------------------------
 * Cortex-M4 NVIC interrupt priority configuration
 *
 * QEMU mps2-an386 implements 8 priority bits (measured via NVIC_IPR0
 * write/readback; typical Cortex-M4 silicon implements 3-4 bits).
 *
 * Any ISR calling FreeRTOS ...FromISR() APIs MUST use a numeric
 * priority >= configMAX_SYSCALL_INTERRUPT_PRIORITY (0x40U) and
 * < configKERNEL_INTERRUPT_PRIORITY (0xFFU), e.g., 0x40U.
 *----------------------------------------------------------*/
#define configPRIO_BITS                           8
#define configKERNEL_INTERRUPT_PRIORITY           ( ( ( 1U << configPRIO_BITS ) - 1U ) << ( 8U - configPRIO_BITS ) )
#define configMAX_SYSCALL_INTERRUPT_PRIORITY      ( 0x40U )
#define configMAX_API_CALL_INTERRUPT_PRIORITY     configMAX_SYSCALL_INTERRUPT_PRIORITY
#define configCHECK_HANDLER_INSTALLATION          1

/*-----------------------------------------------------------
 * Assert macro (routes to application-supplied app_fatal())
 *----------------------------------------------------------*/
#define configASSERT( x )                                     \
    do                                                        \
    {                                                         \
        if( ( x ) == 0 )                                      \
        {                                                     \
            app_fatal( __FILE__, __LINE__ );                  \
        }                                                     \
    } while( 0 )

/*-----------------------------------------------------------
 * Optional API inclusion
 *----------------------------------------------------------*/
#define INCLUDE_uxTaskGetStackHighWaterMark       1
#define INCLUDE_vTaskDelay                        1
#define INCLUDE_xTaskDelayUntil                   1
#define INCLUDE_vTaskSuspend                      1
#define INCLUDE_vTaskPrioritySet                  0
#define INCLUDE_uxTaskPriorityGet                 0
#define INCLUDE_vTaskDelete                       0
#define INCLUDE_vTaskCleanUpResources             0
#define INCLUDE_xTaskGetSchedulerState            0
#define INCLUDE_xTaskGetCurrentTaskHandle         0
#define INCLUDE_xTaskGetIdleTaskHandle            0
#define INCLUDE_eTaskGetState                     0
#define INCLUDE_xTimerPendFunctionCall            0
#define INCLUDE_xTaskAbortDelay                   0
#define INCLUDE_xTaskResumeFromISR                0

/*-----------------------------------------------------------
 * CMSIS vector table handler mappings for ARM_CM3 port
 *----------------------------------------------------------*/
#define vPortSVCHandler                           SVC_Handler
#define xPortPendSVHandler                        PendSV_Handler
#define xPortSysTickHandler                       SysTick_Handler

#endif /* FREERTOS_CONFIG_H */
