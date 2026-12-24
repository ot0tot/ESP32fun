/* SPDX-FileCopyrightText: 2023 Espressif Systems (Shanghai) CO LTD */
/* SPDX-License-Identifier: Apache-2.0 */
/* INTC/PLIC vector geometry derived from pinned vectors_intc.S. Full integer
 * register-save entry is standalone ESP32fun code. No SDK handler is called.
 * The build uses soft-float RV32IMC; this is not an FPU-enabled entry port. */
#if defined(ESP32FUN_ESP32C6) || defined(ESP32FUN_ESP32H2)
#define FUN_VECTOR_CORE_RESERVED 0x98
#else
#define FUN_VECTOR_CORE_RESERVED 0
#endif
    .section .text.fun_irq_vector,"ax",@progbits
    .balign 256
    .option push
    .option norvc
    .global fun_irq_vector
    .type fun_irq_vector,@function
fun_irq_vector:
    .set .Lfun_vector_slot,0
    .rept 32
        .if (.Lfun_vector_slot == 0) || ((.Lfun_vector_slot >= 24) && (.Lfun_vector_slot <= 27)) || ((1 << .Lfun_vector_slot) & FUN_VECTOR_CORE_RESERVED)
            j _trap
        .else
            j fun_irq_entry
        .endif
        .set .Lfun_vector_slot,.Lfun_vector_slot+1
    .endr
    .size fun_irq_vector,.-fun_irq_vector
    .option pop

    .section .text.fun_irq_entry,"ax",@progbits
    .balign 4
    .global fun_irq_entry
    .type fun_irq_entry,@function
fun_irq_entry:
    addi sp,sp,-144
    sw ra,0(sp)
    sw gp,8(sp)
    sw tp,12(sp)
    sw t0,16(sp)
    sw t1,20(sp)
    sw t2,24(sp)
    sw s0,28(sp)
    sw s1,32(sp)
    sw a0,36(sp)
    sw a1,40(sp)
    sw a2,44(sp)
    sw a3,48(sp)
    sw a4,52(sp)
    sw a5,56(sp)
    sw a6,60(sp)
    sw a7,64(sp)
    sw s2,68(sp)
    sw s3,72(sp)
    sw s4,76(sp)
    sw s5,80(sp)
    sw s6,84(sp)
    sw s7,88(sp)
    sw s8,92(sp)
    sw s9,96(sp)
    sw s10,100(sp)
    sw s11,104(sp)
    sw t3,108(sp)
    sw t4,112(sp)
    sw t5,116(sp)
    sw t6,120(sp)
    addi t0,sp,144
    sw t0,4(sp)
    csrr t0,mepc
    sw t0,124(sp)
    csrr t0,mstatus
    sw t0,128(sp)
    csrr a0,mcause
    sw a0,132(sp)
    csrr t0,mtval
    sw t0,136(sp)
    .option push
    .option norelax
    la gp,__global_pointer$
    .option pop
    call fun_irq_dispatch
    lw t0,124(sp)
    csrw mepc,t0
    lw t0,132(sp)
    csrw mcause,t0
    lw t0,136(sp)
    csrw mtval,t0
    lw t0,128(sp)
    csrw mstatus,t0
    lw ra,0(sp)
    lw gp,8(sp)
    lw tp,12(sp)
    lw t0,16(sp)
    lw t1,20(sp)
    lw t2,24(sp)
    lw s0,28(sp)
    lw s1,32(sp)
    lw a0,36(sp)
    lw a1,40(sp)
    lw a2,44(sp)
    lw a3,48(sp)
    lw a4,52(sp)
    lw a5,56(sp)
    lw a6,60(sp)
    lw a7,64(sp)
    lw s2,68(sp)
    lw s3,72(sp)
    lw s4,76(sp)
    lw s5,80(sp)
    lw s6,84(sp)
    lw s7,88(sp)
    lw s8,92(sp)
    lw s9,96(sp)
    lw s10,100(sp)
    lw s11,104(sp)
    lw t3,108(sp)
    lw t4,112(sp)
    lw t5,116(sp)
    lw t6,120(sp)
    lw sp,4(sp)
    mret
    .size fun_irq_entry,.-fun_irq_entry
    .section .note.GNU-stack,"",@progbits
