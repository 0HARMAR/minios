#ifndef MINIOS_APIC_H
#define MINIOS_APIC_H

int apic_init(void);
void apic_eoi(void);
unsigned int apic_id(void);
unsigned long long apic_base(void);

/* Start the periodic LAPIC timer; returns Hz, or 0 if uncalibrated. */
int apic_timer_start(void);
unsigned long long apic_timer_ticks(void);
int apic_timer_hz(void);

#endif /* MINIOS_APIC_H */
