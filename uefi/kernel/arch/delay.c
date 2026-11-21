/*
 * delay.c - short polled delays for the M2b device bring-up.
 *
 * The PIT channel 2 is programmed in mode 0 for each chunk.  The APIC timer
 * calibration also uses channel 2, but it is finished by the time M2b runs.
 * No interrupts are required, so this works with IF=0.
 */
#include "delay.h"
#include "io.h"

typedef unsigned char u8;
typedef unsigned int u32;
typedef unsigned long long u64;

#define PIT_HZ 1193182u
#define PIT_MAX_CHUNK_US 10000u
#define PIT_MAX_GUARD 20000000ULL

static void pit_delay_chunk(u32 us)
{
    u32 count;
    u8 p61;
    u64 guard;

    if (us == 0)
        return;

    count = (u32)(((u64)PIT_HZ * (u64)us) / 1000000ULL);
    if (count == 0)
        count = 1;
    if (count > 0xFFFFu)
        count = 0xFFFFu;

    /* Channel 2, mode 0, LSB/MSB, binary.  Gate off while programming. */
    p61 = inb(0x61);
    outb(0x61, (u8)(p61 & ~0x03u));
    outb(0x43, 0xB0);
    outb(0x42, (u8)(count & 0xFFu));
    outb(0x42, (u8)((count >> 8) & 0xFFu));
    outb(0x61, (u8)((p61 & ~0x02u) | 0x01u));

    for (guard = 0; guard < PIT_MAX_GUARD; guard++) {
        if ((inb(0x61) & 0x20u) != 0)
            return;
    }
}

void delay_us(unsigned int us)
{
    while (us > 0) {
        u32 chunk = us > PIT_MAX_CHUNK_US ? PIT_MAX_CHUNK_US : us;

        pit_delay_chunk(chunk);
        us -= chunk;
    }
}

void delay_ms(unsigned int ms)
{
    while (ms > 0) {
        delay_us(1000);
        ms--;
    }
}
