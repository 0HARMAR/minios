/*
 * apic.c - APIC Local APIC and LAPIC timer.
 *
 * The timer is calibrated against PIT channel 2 (polled, no IRQ).  PIC
 * interrupts are masked by isr_init(); all device interrupts use MSI-X.
 */
#include "apic.h"
#include "isr.h"
#include "io.h"
#include "log.h"
#include "mmio.h"

typedef unsigned int u32;
typedef unsigned long long u64;

#define APIC_MSR 0x1Bu
#define APIC_ID_REG 0x020u
#define APIC_TPR 0x080u
#define APIC_EOI_REG 0x0B0u
#define APIC_SVR 0x0F0u
#define APIC_LVT_TIMER 0x320u
#define APIC_TIMER_INITCNT 0x380u
#define APIC_TIMER_CURCNT 0x390u
#define APIC_TIMER_DIV 0x3E0u
#define APIC_LVT_LINT0 0x350u
#define APIC_LVT_LINT1 0x360u
#define APIC_LVT_ERROR 0x370u

#define APIC_LVT_MASKED 0x00010000u
#define APIC_LVT_PERIODIC 0x00020000u
#define APIC_TIMER_VECTOR 0x30u
#define APIC_SPURIOUS_VECTOR 0xFFu

static volatile u32 *g_apic;
static u64 g_apic_base;

static u64 rdmsr(u32 msr)
{
    u32 lo;
    u32 hi;

    __asm__ volatile("rdmsr" : "=a"(lo), "=d"(hi) : "c"(msr));
    return ((u64)hi << 32) | lo;
}

static void wrmsr(u32 msr, u64 value)
{
    __asm__ volatile("wrmsr"
                     :
                     : "c"(msr), "a"((u32)value), "d"((u32)(value >> 32)));
}

static u32 apic_read(u32 reg)
{
    return g_apic[reg / 4u];
}

static void apic_write(u32 reg, u32 value)
{
    g_apic[reg / 4u] = value;
}

int apic_init(void)
{
    u64 msr;
    u64 base;
    void *mapped;

    msr = rdmsr(APIC_MSR);
    if ((msr & (1ULL << 10)) != 0) {
        /* Prefer xAPIC MMIO; x2APIC MMIO is not available. */
        msr &= ~(1ULL << 10);
        wrmsr(APIC_MSR, msr);
        klog("APIC: x2APIC was enabled; switched to xAPIC MMIO\n");
    }
    if ((msr & (1ULL << 11)) == 0) {
        msr |= (1ULL << 11);
        wrmsr(APIC_MSR, msr);
    }

    base = msr & 0xFFFFF000ULL;
    if (base == 0)
        return -1;

    if (base >= 0x100000000ULL) {
        if (mmio_map(base, 4096, (volatile void **)&mapped) != 0)
            return -2;
        g_apic = (volatile u32 *)mapped;
    } else {
        g_apic = (volatile u32 *)(unsigned long)base;
    }
    g_apic_base = base;

    apic_write(APIC_SVR, 0x100u | APIC_SPURIOUS_VECTOR);
    apic_write(APIC_TPR, 0);
    apic_write(APIC_EOI_REG, 0);
    apic_write(APIC_LVT_LINT0, APIC_LVT_MASKED);
    apic_write(APIC_LVT_LINT1, APIC_LVT_MASKED);
    apic_write(APIC_LVT_ERROR, APIC_LVT_MASKED);
    return 0;
}

void apic_eoi(void)
{
    if (g_apic != (volatile u32 *)0)
        apic_write(APIC_EOI_REG, 0);
}

unsigned int apic_id(void)
{
    if (g_apic == (volatile u32 *)0)
        return 0;
    return (apic_read(APIC_ID_REG) >> 24) & 0xFFu;
}

unsigned long long apic_base(void)
{
    return g_apic_base;
}

static void pit_program_10ms(void)
{
    /* Channel 2, mode 0, LSB/MSB, binary; 11932 ticks ~= 10 ms. */
    outb(0x61, (unsigned char)(inb(0x61) & ~0x03u));
    outb(0x43, 0xB0);
    outb(0x42, 11932u & 0xFFu);
    outb(0x42, (11932u >> 8) & 0xFFu);
    outb(0x61, (unsigned char)((inb(0x61) & ~0x02u) | 0x01u));
}

static int g_apic_timer_hz;

static int pit_wait(void)
{
    u64 i;

    for (i = 0; i < 50000000ULL; i++) {
        if ((inb(0x61) & 0x20u) != 0)
            return 1;
    }
    return 0;
}

int apic_timer_start(void)
{
    u32 current;
    u32 ticks;
    int calibrated;
    int hz;

    apic_write(APIC_LVT_TIMER, APIC_TIMER_VECTOR); /* one-shot, unmasked */
    apic_write(APIC_TIMER_DIV, 0x3);               /* divide by 16 */
    apic_write(APIC_TIMER_INITCNT, 0xFFFFFFFFu);

    pit_program_10ms();
    calibrated = pit_wait();

    current = apic_read(APIC_TIMER_CURCNT);
    ticks = 0xFFFFFFFFu - current;

    apic_write(APIC_LVT_TIMER, APIC_TIMER_VECTOR | APIC_LVT_MASKED);
    apic_write(APIC_TIMER_INITCNT, 0);

    if (!calibrated || current == 0 || ticks < 1000u || ticks > 10000000u) {
        ticks = 0x10000u; /* ~10 ms at 6.25 MHz, fallback */
        hz = 0;
        klog("APIC: LAPIC timer calibration failed; fallback count=0x%x\n",
             ticks);
    } else {
        hz = (int)(ticks * 100u);
        klog("APIC: LAPIC timer calibrated: %u ticks/10ms (%d Hz)\n",
             ticks, hz);
    }

    apic_write(APIC_LVT_TIMER, APIC_TIMER_VECTOR | APIC_LVT_PERIODIC);
    apic_write(APIC_TIMER_INITCNT, ticks);
    g_apic_timer_hz = (hz != 0) ? hz : 100;   /* 10 ms period fallback */
    return hz;
}

int apic_timer_hz(void)
{
    return g_apic_timer_hz;
}

unsigned long long apic_timer_ticks(void)
{
    return g_irq_counts[APIC_TIMER_VECTOR];
}
