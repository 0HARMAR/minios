#ifndef MINIOS_WATCHDOG_H
#define MINIOS_WATCHDOG_H

/*
 * Automatic recovery for unattended test rounds: a hung bring-up must reboot
 * the machine by itself instead of waiting for someone to press the power
 * button.
 *
 * Two independent mechanisms:
 *  - a LAPIC-timer tick that fires even while the kernel is spinning and
 *    resets when the heartbeat has not been kicked for a while,
 *  - a test deadline checked from minios_poll(), for hangs that keep polling
 *    but never make progress.
 */
void minios_watchdog_enable(void);
void minios_watchdog_kick(void);
void minios_watchdog_tick(void);
void minios_watchdog_set_deadline_ms(unsigned long ms);
void minios_watchdog_poll(void);

#endif /* MINIOS_WATCHDOG_H */
