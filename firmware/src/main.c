/*
 * HemoPulse — Static-Only FreeRTOS Application Entry (ARM Cortex-M4 / MPS2-AN386)
 *
 * Strict 3-task priority hierarchy (zero mutexes, zero heap, zero floats):
 *   Pulse_ISR_Task  (priority 3) -> Layer 1 acquisition into SPSC event ring
 *   Classify_Task   (priority 2) -> Layer 2 Q16.16 classification into class ring
 *   Telemetry_Task  (priority 1) -> Layer 3 CRC-32 telemetry & UART0 reporting
 *   Idle Task       (priority 0) -> vApplicationIdleHook()
 */

#include <stdint.h>

#include "FreeRTOS.h"
#include "task.h"

#include "hp_classify.h"
#include "hp_contract.h"
#include "hp_ring.h"

/* Provided by startup_mps2.c */
extern void uart0_puts( const char *s );
extern void uart0_putc( char c );
extern void uart0_put_u32( uint32_t val );
extern void uart0_put_hex32( uint32_t val );
extern void uart0_drain( void );
extern void hp_semi_exit( uint32_t reason );

/* Task priorities (CONTRACT.md §6) */
#define HP_PRIO_PULSE_ISR   ( ( UBaseType_t ) 3U )
#define HP_PRIO_CLASSIFY    ( ( UBaseType_t ) 2U )
#define HP_PRIO_TELEMETRY   ( ( UBaseType_t ) 1U )

/* Task stack depths in 32-bit words (CONTRACT.md §7) */
#define HP_STACK_PULSE_WORDS      ( 512U )
#define HP_STACK_CLASSIFY_WORDS   ( 512U )
#define HP_STACK_TELEMETRY_WORDS  ( 768U )

/* Deterministic boot verification burst count */
#define HP_BOOT_SAMPLE_COUNT      ( 7U )

/* Static FreeRTOS kernel objects & stacks */
static StaticTask_t g_idle_tcb;
static StackType_t  g_idle_stack[ configMINIMAL_STACK_SIZE ];

static StaticTask_t g_pulse_tcb;
static StackType_t  g_pulse_stack[ HP_STACK_PULSE_WORDS ];
static TaskHandle_t g_pulse_handle;

static StaticTask_t g_classify_tcb;
static StackType_t  g_classify_stack[ HP_STACK_CLASSIFY_WORDS ];
static TaskHandle_t g_classify_handle;

static StaticTask_t g_telemetry_tcb;
static StackType_t  g_telemetry_stack[ HP_STACK_TELEMETRY_WORDS ];
static TaskHandle_t g_telemetry_handle;

/* Static lock-free SPSC rings & pipeline state */
static hp_event_ring_t      g_event_ring;
static hp_class_ring_t      g_class_ring;
static hp_classify_state_t  g_classify_state;
static hp_telemetry_frame_t g_telemetry_frame;
static hp_health_record_t   g_health_record;

static volatile uint32_t g_idle_counter;
static volatile uint32_t g_frame_seq;
static volatile uint8_t  g_boot_done;

/* Required FreeRTOS static Idle task memory hook */
void vApplicationGetIdleTaskMemory( StaticTask_t **ppxIdleTaskTCBBuffer,
                                    StackType_t **ppxIdleTaskStackBuffer,
                                    configSTACK_DEPTH_TYPE *puxIdleTaskStackSize )
{
    *ppxIdleTaskTCBBuffer   = &g_idle_tcb;
    *ppxIdleTaskStackBuffer = g_idle_stack;
    *puxIdleTaskStackSize   = ( configSTACK_DEPTH_TYPE ) configMINIMAL_STACK_SIZE;
}

/* Required FreeRTOS Idle hook */
void vApplicationIdleHook( void )
{
    g_idle_counter++;
}

/* Required FreeRTOS stack overflow hook (method 2) */
void vApplicationStackOverflowHook( TaskHandle_t xTask, char *pcTaskName )
{
    ( void ) xTask;
    uart0_puts( "STACK_OVERFLOW " );
    uart0_puts( ( pcTaskName != NULL ) ? pcTaskName : "unknown" );
    uart0_putc( '\n' );
    app_fatal( __FILE__, __LINE__ );
}

/* Layer 1: Pulse acquisition task (highest priority) */
static void pulse_isr_task( void *arg )
{
    ( void ) arg;

    static const hp_pulse_event_t boot_events[ HP_BOOT_SAMPLE_COUNT ] =
    {
        /* seq, timestamp_us, ch_a_q16 (fL),         ch_b_q16,            width_us, flags */
        { 0U,   100U,         ( hp_q16_t )( 1 * 65536 ),   ( hp_q16_t )( 1 * 65536 ),  6U,  HP_EVT_FLAG_NONE }, /* DEBRIS */
        { 1U,   200U,         ( hp_q16_t )( 10 * 65536 ),  ( hp_q16_t )( 3 * 65536 ),  8U,  HP_EVT_FLAG_NONE }, /* PLT */
        { 2U,   300U,         ( hp_q16_t )( 90 * 65536 ),  ( hp_q16_t )( 5 * 65536 ),  12U, HP_EVT_FLAG_NONE }, /* RBC */
        { 3U,   400U,         ( hp_q16_t )( 110 * 65536 ), ( hp_q16_t )( 25 * 65536 ), 14U, HP_EVT_FLAG_NONE }, /* WBC (optical overlap) */
        { 4U,   500U,         ( hp_q16_t )( 220 * 65536 ), ( hp_q16_t )( 15 * 65536 ), 20U, HP_EVT_FLAG_NONE }, /* WBC (volume) */
        { 5U,   510U,         ( hp_q16_t )( 90 * 65536 ),  ( hp_q16_t )( 5 * 65536 ),  12U, HP_EVT_FLAG_NONE }, /* COINCIDENCE (dt=10us < 15us) */
        { 6U,   700U,         ( hp_q16_t )( 500 * 65536 ), ( hp_q16_t )( 5 * 65536 ),  12U, HP_EVT_FLAG_NONE }  /* ARTIFACT (> 450 fL) */
    };

    for( uint32_t i = 0U; i < HP_BOOT_SAMPLE_COUNT; i++ )
    {
        ( void ) hp_event_ring_push( &g_event_ring, &boot_events[ i ] );
        if( g_classify_handle != NULL )
        {
            xTaskNotifyGive( g_classify_handle );
        }
    }

    for( ;; )
    {
        /* Wait indefinitely for future DMA/timer ISR FromISR notifications. */
        ( void ) ulTaskNotifyTake( pdTRUE, portMAX_DELAY );
    }
}

/* Layer 2: Fixed-point Q16.16 classification task */
static void classify_task( void *arg )
{
    ( void ) arg;
    hp_pulse_event_t evt;
    hp_class_record_t rec;

    for( ;; )
    {
        ( void ) ulTaskNotifyTake( pdTRUE, pdMS_TO_TICKS( 10U ) );

        while( hp_event_ring_pop( &g_event_ring, &evt ) != 0U )
        {
            const uint8_t ovf = hp_event_ring_take_overflow_latch( &g_event_ring );
            hp_classify_event( &g_classify_state, &evt, ovf, &rec );
            ( void ) hp_class_ring_push( &g_class_ring, &rec );
        }

        if( ( g_classify_state.classified_total >= HP_BOOT_SAMPLE_COUNT ) &&
            ( g_boot_done == 0U ) &&
            ( g_telemetry_handle != NULL ) )
        {
            xTaskNotifyGive( g_telemetry_handle );
        }
    }
}

/* Layer 3: Telemetry & UART0 reporting task (lowest active priority) */
static void telemetry_task( void *arg )
{
    ( void ) arg;
    hp_class_record_t rec;

    for( ;; )
    {
        ( void ) ulTaskNotifyTake( pdTRUE, pdMS_TO_TICKS( 50U ) );

        while( hp_class_ring_pop( &g_class_ring, &rec ) != 0U )
        {
            uart0_puts( "REC seq=" );
            uart0_put_u32( rec.seq );
            uart0_puts( " cls=" );
            uart0_put_u32( ( uint32_t ) rec.class_code );
            uart0_puts( " flg=" );
            uart0_put_hex32( ( uint32_t ) rec.flags );
            uart0_putc( '\n' );
        }

        if( ( g_classify_state.classified_total >= HP_BOOT_SAMPLE_COUNT ) &&
            ( g_boot_done == 0U ) )
        {
            const uint32_t seq = g_frame_seq;
            g_frame_seq = seq + 1U;

            hp_classify_build_telemetry( &g_classify_state,
                                         seq,
                                         g_event_ring.drop_count + g_class_ring.drop_count,
                                         g_event_ring.overflow_count + g_class_ring.overflow_count,
                                         &g_telemetry_frame );

            /* Firmware-only health record kept separate from telemetry CRC-32 */
            g_health_record.stack_hwm_words[ 0 ] =
                ( uint32_t ) uxTaskGetStackHighWaterMark( g_pulse_handle );
            g_health_record.stack_hwm_words[ 1 ] =
                ( uint32_t ) uxTaskGetStackHighWaterMark( g_classify_handle );
            g_health_record.stack_hwm_words[ 2 ] =
                ( uint32_t ) uxTaskGetStackHighWaterMark( g_telemetry_handle );
            g_health_record.idle_counter = g_idle_counter;

            uart0_puts( "TLM raw=" );
            uart0_put_u32( g_telemetry_frame.raw_total );
            uart0_puts( " corr=" );
            uart0_put_u32( g_telemetry_frame.corrected_total );
            uart0_puts( " drop=" );
            uart0_put_u32( g_telemetry_frame.drop_count );
            uart0_puts( " mean_q16=" );
            uart0_put_hex32( ( uint32_t ) g_telemetry_frame.mean_metric_q16 );
            uart0_puts( " crc32=" );
            uart0_put_hex32( g_telemetry_frame.crc32 );
            uart0_putc( '\n' );

            uart0_puts( "HWM p=" );
            uart0_put_u32( g_health_record.stack_hwm_words[ 0 ] );
            uart0_puts( " c=" );
            uart0_put_u32( g_health_record.stack_hwm_words[ 1 ] );
            uart0_puts( " t=" );
            uart0_put_u32( g_health_record.stack_hwm_words[ 2 ] );
            uart0_puts( " idle=" );
            uart0_put_u32( g_health_record.idle_counter );
            uart0_putc( '\n' );

            uart0_puts( "HEMOPULSE_BOOT_OK\n" );
            g_boot_done = 1U;
            uart0_drain();
            hp_semi_exit( 0x20026U ); /* ADP_Stopped_ApplicationExit */
        }
    }
}

int main( void )
{
    hp_event_ring_init( &g_event_ring );
    hp_class_ring_init( &g_class_ring );
    hp_classify_init( &g_classify_state );

    g_idle_counter = 0U;
    g_frame_seq    = 0U;
    g_boot_done    = 0U;

    uart0_puts( "HEMOPULSE_START\n" );

    g_pulse_handle = xTaskCreateStatic(
        pulse_isr_task,
        "Pulse_ISR",
        HP_STACK_PULSE_WORDS,
        NULL,
        HP_PRIO_PULSE_ISR,
        g_pulse_stack,
        &g_pulse_tcb );

    g_classify_handle = xTaskCreateStatic(
        classify_task,
        "Classify",
        HP_STACK_CLASSIFY_WORDS,
        NULL,
        HP_PRIO_CLASSIFY,
        g_classify_stack,
        &g_classify_tcb );

    g_telemetry_handle = xTaskCreateStatic(
        telemetry_task,
        "Telemetry",
        HP_STACK_TELEMETRY_WORDS,
        NULL,
        HP_PRIO_TELEMETRY,
        g_telemetry_stack,
        &g_telemetry_tcb );

    configASSERT( g_pulse_handle != NULL );
    configASSERT( g_classify_handle != NULL );
    configASSERT( g_telemetry_handle != NULL );

    vTaskStartScheduler();

    /* Scheduler never returns under normal operation. */
    app_fatal( __FILE__, __LINE__ );
    return 0;
}
