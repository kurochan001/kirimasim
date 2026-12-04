// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#if defined(__APPLE__)
#define C(name) _##name
#else
#define C(name) name
#endif
.text
#if defined(__APPLE__)
.private_extern C(kirima_dpi_fiber_swap)
.private_extern C(kirima_dpi_fiber_init)
#else
.hidden kirima_dpi_fiber_swap
.hidden kirima_dpi_fiber_init
#endif
#if defined(__aarch64__)
.p2align 2
.globl C(kirima_dpi_fiber_swap)
C(kirima_dpi_fiber_swap):
    stp x19, x20, [x0, #0]
    stp x21, x22, [x0, #16]
    stp x23, x24, [x0, #32]
    stp x25, x26, [x0, #48]
    stp x27, x28, [x0, #64]
    stp x29, x30, [x0, #80]
    mov x9, sp
    mrs x10, fpcr
    stp x9, x10, [x0, #96]
    stp d8, d9, [x0, #112]
    stp d10, d11, [x0, #128]
    stp d12, d13, [x0, #144]
    stp d14, d15, [x0, #160]
    mrs x9, fpsr
    str x9, [x0, #176]
    ldr x9, [x1, #176]
    msr fpsr, x9
    ldp d14, d15, [x1, #160]
    ldp d12, d13, [x1, #144]
    ldp d10, d11, [x1, #128]
    ldp d8, d9, [x1, #112]
    ldp x9, x10, [x1, #96]
    msr fpcr, x10
    mov sp, x9
    ldp x29, x30, [x1, #80]
    ldp x27, x28, [x1, #64]
    ldp x25, x26, [x1, #48]
    ldp x23, x24, [x1, #32]
    ldp x21, x22, [x1, #16]
    ldp x19, x20, [x1, #0]
    ret
.globl C(kirima_dpi_fiber_init)
C(kirima_dpi_fiber_init):
    stp x2, x3, [x0, #0]
    adr x9, .Lenter
    str x9, [x0, #88]
    mov x9, x1
    mrs x10, fpcr
    stp x9, x10, [x0, #96]
    mrs x9, fpsr
    str x9, [x0, #176]
    ret
.Lenter:
    mov x0, x19
    blr x20
    brk #0
#elif defined(__x86_64__) && defined(__linux__)
.p2align 4
.globl kirima_dpi_fiber_swap
kirima_dpi_fiber_swap:
    movq %rbx, 0(%rdi)
    movq %rbp, 8(%rdi)
    movq %r12, 16(%rdi)
    movq %r13, 24(%rdi)
    movq %r14, 32(%rdi)
    movq %r15, 40(%rdi)
    movq %rsp, 48(%rdi)
    stmxcsr 56(%rdi)
    fnstcw 60(%rdi)
    movq 0(%rsi), %rbx
    movq 8(%rsi), %rbp
    movq 16(%rsi), %r12
    movq 24(%rsi), %r13
    movq 32(%rsi), %r14
    movq 40(%rsi), %r15
    movq 48(%rsi), %rsp
    ldmxcsr 56(%rsi)
    fldcw 60(%rsi)
    ret
.globl kirima_dpi_fiber_init
kirima_dpi_fiber_init:
    movq %rdx, 16(%rdi)
    movq %rcx, 24(%rdi)
    leaq .Lenter(%rip), %rax
    subq $8, %rsi
    movq %rax, (%rsi)
    movq %rsi, 48(%rdi)
    stmxcsr 56(%rdi)
    fnstcw 60(%rdi)
    ret
.Lenter:
    movq %r12, %rdi
    call *%r13
    ud2
#else
#error unsupported architecture
#endif
#if defined(__ELF__)
.section .note.GNU-stack,"",@progbits
#endif
