#ifndef MINIOS_DELAY_H
#define MINIOS_DELAY_H

/*
 * Polled PIT-channel-2 delays.  Interrupts are disabled in the kernel after
 * the IRQ probe, so LAPIC-timer ticks cannot be used for short waits.
 * These delays are only for device bring-up (microseconds to milliseconds).
 */
void delay_us(unsigned int us);
void delay_ms(unsigned int ms);

#endif /* MINIOS_DELAY_H */
