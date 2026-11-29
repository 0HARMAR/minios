/*
 * Watchdog / automatic reboot for the mini-OS bring-up image.
 */
#include "watchdog.h"
#include "apic.h"
#include "log.h"

extern unsigned long minios_jiffies(void);
extern void minios_log_flush(void);

#define WATCHDOG_STALL_SECONDS 20

static unsigned long long wd_last_kick;
static int wd_hz;
static unsigned long wd_deadline_ms;

static void watchdog_reset(const char *why)
{
    klog("WATCHDOG: %s - rebooting\n", why);
    minios_log_flush();

    /* PCH reset: full reset (0x06) after asserting it (0x02). */
    __asm__ volatile("outb %0, %1" :: "a"((unsigned char)0x02),
                     "Nd"((unsigned short)0xCF9));
    __asm__ volatile("outb %0, %1" :: "a"((unsigned char)0x06),
                     "Nd"((unsigned short)0xCF9));
    for (;;)
        __asm__ volatile("cli; hlt");
}

void minios_watchdog_enable(void)
{
    wd_hz = apic_timer_hz();
    wd_last_kick = apic_timer_ticks();
    /* Interrupts stay enabled from here on so the timer can act as a
     * last-resort watchdog.  Only the LAPIC timer is unmasked. */
    __asm__ volatile("sti" : : : "memory");
    klog("WATCHDOG: armed (timer %d Hz, stall limit %d s)\n", wd_hz,
         WATCHDOG_STALL_SECONDS);
}

void minios_watchdog_kick(void)
{
    extern void minios_log_note_kick(void);

    minios_log_note_kick();
    wd_last_kick = apic_timer_ticks();
}

void minios_watchdog_tick(void)
{
    unsigned long long now;

    if (wd_hz <= 0)
        return;

    now = apic_timer_ticks();
    if (now - wd_last_kick > (unsigned long long)wd_hz * WATCHDOG_STALL_SECONDS)
        watchdog_reset("no progress (timer)");
}

void minios_watchdog_set_deadline_ms(unsigned long ms)
{
    wd_deadline_ms = minios_jiffies() + ms;
}

void minios_watchdog_poll(void)
{
    if (wd_deadline_ms != 0 && minios_jiffies() > wd_deadline_ms)
        watchdog_reset("test deadline exceeded");
}
