/*
 * HemoPulse — Bare-Metal Startup & MPS2-AN386 Support (ARM Cortex-M4)
 *
 * Provides:
 *   - Cortex-M4 vector table wired directly to FreeRTOS ARM_CM3 handlers
 *     (SVC_Handler, PendSV_Handler, SysTick_Handler)
 *   - .data copy / .bss zero initialization in Reset_Handler
 *   - Freestanding memcpy / memset (no libc / no heap)
 *   - CMSDK UART0 polled TX helpers (0x40004000) & semihosting exit
 *   - app_fatal(file, line) target for configASSERT()
 */

#include <stddef.h>
#include <stdint.h>

/* CMSDK UART0 registers on QEMU mps2-an386 */
#define UART0_DATA     ( *( ( volatile uint32_t * ) 0x40004000U ) )
#define UART0_STATE    ( *( ( volatile uint32_t * ) 0x40004004U ) )
#define UART0_CTRL     ( *( ( volatile uint32_t * ) 0x40004008U ) )
#define UART0_BAUDDIV  ( *( ( volatile uint32_t * ) 0x40004010U ) )

#define UART0_STATE_TX_FULL  ( 1U << 0U )
#define UART0_CTRL_TX_EN     ( 1U << 0U )

/* Linker-provided symbols (firmware/linker.ld) */
extern uint32_t _estack;
extern uint32_t _sidata;
extern uint32_t _sdata;
extern uint32_t _edata;
extern uint32_t _sbss;
extern uint32_t _ebss;

extern int main( void );

/* FreeRTOS ARM_CM3 handlers mapped via FreeRTOSConfig.h */
extern void SVC_Handler( void );
extern void PendSV_Handler( void );
extern void SysTick_Handler( void );

void Reset_Handler( void );
void Default_Handler( void );
void app_fatal( const char *file, int line );

void uart0_init( void );
void uart0_putc( char c );
void uart0_puts( const char *s );
void uart0_put_u32( uint32_t val );
void uart0_put_hex32( uint32_t val );
void uart0_drain( void );
void hp_semi_exit( uint32_t reason );

/* Freestanding memory primitives (required under -nostdlib) */
void *memcpy( void *dst, const void *src, size_t n );
void *memset( void *dst, int c, size_t n );

void *memcpy( void *dst, const void *src, size_t n )
{
    uint8_t *d = ( uint8_t * ) dst;
    const uint8_t *s = ( const uint8_t * ) src;

    for( size_t i = 0U; i < n; i++ )
    {
        d[ i ] = s[ i ];
    }

    return dst;
}

void *memset( void *dst, int c, size_t n )
{
    uint8_t *d = ( uint8_t * ) dst;
    const uint8_t b = ( uint8_t ) c;

    for( size_t i = 0U; i < n; i++ )
    {
        d[ i ] = b;
    }

    return dst;
}

void uart0_init( void )
{
    UART0_BAUDDIV = 16U;
    UART0_CTRL    = UART0_CTRL_TX_EN;
}

void uart0_putc( char c )
{
    while( ( UART0_STATE & UART0_STATE_TX_FULL ) != 0U )
    {
        /* Wait for TX FIFO space. */
    }
    UART0_DATA = ( uint32_t )( uint8_t ) c;
}

void uart0_puts( const char *s )
{
    if( s == NULL )
    {
        return;
    }

    while( *s != '\0' )
    {
        uart0_putc( *s++ );
    }
}

void uart0_put_u32( uint32_t val )
{
    char buf[ 11 ];
    uint32_t idx = 0U;

    if( val == 0U )
    {
        uart0_putc( '0' );
        return;
    }

    while( val > 0U )
    {
        buf[ idx++ ] = ( char )( '0' + ( val % 10U ) );
        val /= 10U;
    }

    while( idx > 0U )
    {
        uart0_putc( buf[ --idx ] );
    }
}

void uart0_put_hex32( uint32_t val )
{
    static const char hex[] = "0123456789ABCDEF";
    uart0_puts( "0x" );
    for( int shift = 28; shift >= 0; shift -= 4 )
    {
        uart0_putc( hex[ ( val >> ( uint32_t ) shift ) & 0xFU ] );
    }
}

void uart0_drain( void )
{
    for( volatile uint32_t i = 0U; i < 200000U; i++ )
    {
        /* Brief delay so QEMU flushes UART serial file before exit. */
    }
}

void hp_semi_exit( uint32_t reason )
{
    register uint32_t r0 __asm__( "r0" ) = 0x18U;
    register uint32_t r1 __asm__( "r1" ) = reason;
    __asm__ volatile( "bkpt 0xAB" : : "r"( r0 ), "r"( r1 ) : "memory" );
}

void app_fatal( const char *file, int line )
{
    __asm__ volatile( "cpsid i" : : : "memory" );
    uart0_puts( "FATAL " );
    uart0_puts( ( file != NULL ) ? file : "unknown" );
    uart0_putc( ':' );
    if( line < 0 )
    {
        uart0_putc( '-' );
        uart0_put_u32( ( uint32_t )( -( line + 1 ) ) + 1U );
    }
    else
    {
        uart0_put_u32( ( uint32_t ) line );
    }
    uart0_putc( '\n' );
    uart0_drain();
    hp_semi_exit( 0x20024U ); /* ADP_Stopped_InternalError */

    for( ;; )
    {
    }
}

void Default_Handler( void )
{
    app_fatal( "FAULT_IRQ", 0 );
}

void Reset_Handler( void )
{
    const uint32_t *src = &_sidata;
    uint32_t *dst = &_sdata;
    const uintptr_t data_end = ( uintptr_t ) &_edata;
    const uintptr_t bss_end = ( uintptr_t ) &_ebss;

    while( ( uintptr_t ) dst < data_end )
    {
        *dst++ = *src++;
    }

    dst = &_sbss;
    while( ( uintptr_t ) dst < bss_end )
    {
        *dst++ = 0U;
    }

    uart0_init();
    ( void ) main();

    uart0_drain();
    hp_semi_exit( 0x20026U ); /* ADP_Stopped_ApplicationExit */

    for( ;; )
    {
    }
}

/* Cortex-M4 exception vector table (16 core exceptions) */
__attribute__( ( section( ".vectors" ), used ) )
void ( * const g_vector_table[ 16 ] )( void ) =
{
    ( void ( * )( void ) ) &_estack, /*  0: Initial MSP */
    Reset_Handler,                    /*  1: Reset */
    Default_Handler,                  /*  2: NMI */
    Default_Handler,                  /*  3: HardFault */
    Default_Handler,                  /*  4: MemManage */
    Default_Handler,                  /*  5: BusFault */
    Default_Handler,                  /*  6: UsageFault */
    NULL,                             /*  7: Reserved */
    NULL,                             /*  8: Reserved */
    NULL,                             /*  9: Reserved */
    NULL,                             /* 10: Reserved */
    SVC_Handler,                      /* 11: SVCall (FreeRTOS vPortSVCHandler) */
    Default_Handler,                  /* 12: DebugMon */
    NULL,                             /* 13: Reserved */
    PendSV_Handler,                   /* 14: PendSV (FreeRTOS xPortPendSVHandler) */
    SysTick_Handler                   /* 15: SysTick (FreeRTOS xPortSysTickHandler) */
};
