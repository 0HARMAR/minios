#!/usr/bin/env python3
"""Generate 256 ISR stubs + the stub table used by the Mini-OS IRQ probe."""

ERROR_CODE_VECTORS = {8, 10, 11, 12, 13, 14, 17, 21, 29, 30}

out = []
out.append(".section .text")
out.append(".extern isr_dispatch")
out.append("")

for vector in range(256):
    out.append(".global isr%d" % vector)
    out.append("isr%d:" % vector)
    if vector not in ERROR_CODE_VECTORS:
        out.append("    pushq $0")
    # Force a 32-bit push; GAS would otherwise use a sign-extended imm8
    # for vectors >= 128 and store a negative vector value.
    out.append("    .byte 0x68")
    out.append("    .long %d" % vector)
    out.append("    jmp isr_common")
    out.append("")

out += [
    "isr_common:",
    "    pushq %r15",
    "    pushq %r14",
    "    pushq %r13",
    "    pushq %r12",
    "    pushq %r11",
    "    pushq %r10",
    "    pushq %r9",
    "    pushq %r8",
    "    pushq %rbp",
    "    pushq %rdi",
    "    pushq %rsi",
    "    pushq %rdx",
    "    pushq %rcx",
    "    pushq %rbx",
    "    pushq %rax",
    "    movq %rsp, %rdi",
    "    movq %rsp, %rbx",
    "    andq $-16, %rsp",
    "    call isr_dispatch",
    "    movq %rbx, %rsp",
    "    popq %rax",
    "    popq %rbx",
    "    popq %rcx",
    "    popq %rdx",
    "    popq %rsi",
    "    popq %rdi",
    "    popq %rbp",
    "    popq %r8",
    "    popq %r9",
    "    popq %r10",
    "    popq %r11",
    "    popq %r12",
    "    popq %r13",
    "    popq %r14",
    "    popq %r15",
    "    addq $16, %rsp",
    "    iretq",
    "",
    ".section .rodata",
    ".global isr_stub_table",
    "isr_stub_table:",
]

for vector in range(256):
    out.append("    .quad isr%d" % vector)

out += [
    "",
    '.section .note.GNU-stack,"",@progbits',
]

print("\n".join(out))
