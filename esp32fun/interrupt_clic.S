/* SPDX-License-Identifier: MIT */
/* CLIC trap entry (ESP32-C5): mtvec mode 3, every interrupt non-vectored
 * (SHV clear), so exceptions and interrupts arrive at the 64-byte aligned
 * base. Exceptions go to the startup trap handler; interrupts take the same
 * full integer register save as interrupt_riscv.S. mcause is saved and
 * restored with mstatus, so mret returns to the interrupted level (MPIL).
 * Soft-float RV32IMC build: no FPU state. */
    .section .text.fun_clic_vector,"ax",@progbits
    .balign 64
    .option push
    .option norvc
    .global fun_clic_vector
    .type fun_clic_vector,@function
fun_clic_vector:
    addi sp,sp,-16
    sw t0,0(sp)
    csrr t0,mcause
    bltz t0,1f
    lw t0,0(sp)
    addi sp,sp,16
    j _trap
1:
    lw t0,0(sp)
    addi sp,sp,16
    j fun_clic_entry
    .size fun_clic_vector,.-fun_clic_vector
    .option pop

    .section .text.fun_clic_entry,"ax",@progbits
    .balign 4
    .global fun_clic_entry
    .type fun_clic_entry,@function
fun_clic_entry:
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
    .size fun_clic_entry,.-fun_clic_entry
    .section .note.GNU-stack,"",@progbits
