/* Puts an invalid instruction (ud2) at the start of the PS/2 handler. */
#include <stdint.h>
extern uint8_t spl_ps2_interrupt[];
uint64_t test_ps2_break_handler(void)
{
    *(volatile uint16_t *)(void *)spl_ps2_interrupt = 0x0B0F;
    return (uint64_t)(uintptr_t)spl_ps2_interrupt;
}
