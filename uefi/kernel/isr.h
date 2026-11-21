#ifndef MINIOS_ISR_H
#define MINIOS_ISR_H

/*
 * Stack layout produced by the generated stubs:
 *   [rax][rbx][rcx][rdx][rsi][rdi][rbp][r8..r15][vector][error][rip][cs][rflags][rsp][ss]
 */
struct isr_frame {
    unsigned long long rax;
    unsigned long long rbx;
    unsigned long long rcx;
    unsigned long long rdx;
    unsigned long long rsi;
    unsigned long long rdi;
    unsigned long long rbp;
    unsigned long long r8;
    unsigned long long r9;
    unsigned long long r10;
    unsigned long long r11;
    unsigned long long r12;
    unsigned long long r13;
    unsigned long long r14;
    unsigned long long r15;
    unsigned long long vector;
    unsigned long long error;
    unsigned long long rip;
    unsigned long long cs;
    unsigned long long rflags;
    unsigned long long rsp;
    unsigned long long ss;
};

void isr_init(void);
void isr_dispatch(struct isr_frame *frame);

extern volatile unsigned long long g_irq_counts[256];

#endif /* MINIOS_ISR_H */
