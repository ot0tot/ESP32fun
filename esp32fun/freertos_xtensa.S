/*
 * SPDX-FileCopyrightText: 2015-2019 Cadence Design Systems, Inc.
 *
 * SPDX-License-Identifier: MIT
 *
 * SPDX-FileContributor: 2016-2023 Espressif Systems (Shanghai) CO LTD
 */
/*
 * Copyright (c) 2015-2019 Cadence Design Systems, Inc.
 *
 * Permission is hereby granted, free of charge, to any person obtaining
 * a copy of this software and associated documentation files (the
 * "Software"), to deal in the Software without restriction, including
 * without limitation the rights to use, copy, modify, merge, publish,
 * distribute, sublicense, and/or sell copies of the Software, and to
 * permit persons to whom the Software is furnished to do so, subject to
 * the following conditions:
 *
 * The above copyright notice and this permission notice shall be included
 * in all copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND,
 * EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF
 * MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT.
 * IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY
 * CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT,
 * TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE
 * SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.
 */
/*
 * tie-asm.h -- compile-time HAL assembler definitions dependent on CORE & TIE
 *
 *  NOTE:  This header file is not meant to be included directly.
 */

/* This header file contains assembly-language definitions (assembly
   macros, etc.) for this specific Xtensa processor's TIE extensions
   and options.  It is customized to this Xtensa processor configuration.

   Customer ID=15128; Build=0x90f1f; Copyright (c) 1999-2021 Cadence Design Systems Inc.

   Permission is hereby granted, free of charge, to any person obtaining
   a copy of this software and associated documentation files (the
   "Software"), to deal in the Software without restriction, including
   without limitation the rights to use, copy, modify, merge, publish,
   distribute, sublicense, and/or sell copies of the Software, and to
   permit persons to whom the Software is furnished to do so, subject to
   the following conditions:

   The above copyright notice and this permission notice shall be included
   in all copies or substantial portions of the Software.

   THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND,
   EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF
   MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT.
   IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY
   CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT,
   TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE
   SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.  */


/*
 * SPDX-FileCopyrightText: 2015-2019 Cadence Design Systems, Inc.
 *
 * SPDX-License-Identifier: MIT
 *
 * SPDX-FileContributor: 2016-2023 Espressif Systems (Shanghai) CO LTD
 */
/*
 * Copyright (c) 2015-2019 Cadence Design Systems, Inc.
 *
 * Permission is hereby granted, free of charge, to any person obtaining
 * a copy of this software and associated documentation files (the
 * "Software"), to deal in the Software without restriction, including
 * without limitation the rights to use, copy, modify, merge, publish,
 * distribute, sublicense, and/or sell copies of the Software, and to
 * permit persons to whom the Software is furnished to do so, subject to
 * the following conditions:
 *
 * The above copyright notice and this permission notice shall be included
 * in all copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND,
 * EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF
 * MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT.
 * IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY
 * CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT,
 * TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE
 * SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.
 */

/* ESP32fun adaptation: only window spill/fill and alloca vectors are taken
 * from ESP-IDF v5.3.1 xtensa_vectors.S. The interrupt context implementation
 * below is standalone: save/restore every physical AR, never exchange a1
 * inside a ROM C callback. Optional-state sequences match our licensed
 * interrupt_xtensa_{legacy,s3}.S adaptations. No SDK headers or libraries.
 * PS.EXCM stays set and WOE clear while rotating windows. The task's full
 * WINDOWSTART is restored only after canonical ISR windows are discarded. */
#include "freertos_xtensa_frame.h"
    .section .text.fun_rtos_vector,"ax",@progbits
    .literal_position
    .balign 1024
    .global fun_rtos_vector
fun_rtos_vector:
    .org    fun_rtos_vector+0x0
    .global fun_rtos_WindowOverflow4
fun_rtos_WindowOverflow4:

    s32e    a0, a5, -16     /* save a0 to call[j+1]'s stack frame */
    s32e    a1, a5, -12     /* save a1 to call[j+1]'s stack frame */
    s32e    a2, a5,  -8     /* save a2 to call[j+1]'s stack frame */
    s32e    a3, a5,  -4     /* save a3 to call[j+1]'s stack frame */
    rfwo                    /* rotates back to call[i] position */

/*
--------------------------------------------------------------------------------
Window Underflow Exception for Call4

Invoked by RETW returning from call[i+1] to call[i]
where call[i]'s registers must be reloaded (not live in ARs);
where call[i] had done a call4 to call[i+1].
On entry here:
        window rotated to call[i] start point;
        a0-a3 are undefined, must be reloaded with call[i].reg[0..3];
        a4-a15 must be preserved (they are call[i+1].reg[0..11]);
        a5 is call[i+1]'s stack pointer.
--------------------------------------------------------------------------------
*/

    .org    fun_rtos_vector+0x40
    .global fun_rtos_WindowUnderflow4
fun_rtos_WindowUnderflow4:

    l32e    a0, a5, -16     /* restore a0 from call[i+1]'s stack frame */
    l32e    a1, a5, -12     /* restore a1 from call[i+1]'s stack frame */
    l32e    a2, a5,  -8     /* restore a2 from call[i+1]'s stack frame */
    l32e    a3, a5,  -4     /* restore a3 from call[i+1]'s stack frame */
    rfwu

/*
--------------------------------------------------------------------------------
Handle alloca exception generated by interruptee executing 'movsp'.
This uses space between the window vectors, so is essentially "free".
All interruptee's regs are intact except a0 which is saved in EXCSAVE1,
and PS.EXCM has been set by the exception hardware (can't be interrupted).
The fact the alloca exception was taken means the registers associated with
the base-save area have been spilled and will be restored by the underflow
handler, so those 4 registers are available for scratch.
The code is optimized to avoid unaligned branches and minimize cache misses.
--------------------------------------------------------------------------------
*/

    .align  4
    .global fun_rtos_alloca
fun_rtos_alloca:

    rsr     a0, WINDOWBASE  /* grab WINDOWBASE before rotw changes it */
    rotw    -1              /* WINDOWBASE goes to a4, new a0-a3 are scratch */
    rsr     a2, PS
    extui   a3, a2, 8, 4
    xor     a3, a3, a4      /* bits changed from old to current windowbase */
    rsr     a4, EXCSAVE1   /* restore original a0 (now in a4) */
    slli    a3, a3, 8
    xor     a2, a2, a3      /* flip changed bits in old window base */
    wsr     a2, PS          /* update PS.OWB to new window base */
    rsync

    bbci a4, 31, fun_rtos_WindowUnderflow4
    rotw    -1              /* original a0 goes to a8 */
    bbci a8, 30, fun_rtos_WindowUnderflow8
    rotw    -1
    j               fun_rtos_WindowUnderflow12

/*
--------------------------------------------------------------------------------
Window Overflow Exception for Call8

Invoked if a call[i] referenced a register (a4-a15)
that contains data from ancestor call[j];
call[j] had done a call8 to call[j+1].
On entry here:
    window rotated to call[j] start point;
        a0-a7 are registers to be saved;
        a8-a15 must be preserved;
        a9 is call[j+1]'s stack pointer.
--------------------------------------------------------------------------------
*/

    .org    fun_rtos_vector+0x80
    .global fun_rtos_WindowOverflow8
fun_rtos_WindowOverflow8:

    s32e    a0, a9, -16     /* save a0 to call[j+1]'s stack frame */
    l32e    a0, a1, -12     /* a0 <- call[j-1]'s sp
                               (used to find end of call[j]'s frame) */
    s32e    a1, a9, -12     /* save a1 to call[j+1]'s stack frame */
    s32e    a2, a9,  -8     /* save a2 to call[j+1]'s stack frame */
    s32e    a3, a9,  -4     /* save a3 to call[j+1]'s stack frame */
    s32e    a4, a0, -32     /* save a4 to call[j]'s stack frame */
    s32e    a5, a0, -28     /* save a5 to call[j]'s stack frame */
    s32e    a6, a0, -24     /* save a6 to call[j]'s stack frame */
    s32e    a7, a0, -20     /* save a7 to call[j]'s stack frame */
    rfwo                    /* rotates back to call[i] position */

/*
--------------------------------------------------------------------------------
Window Underflow Exception for Call8

Invoked by RETW returning from call[i+1] to call[i]
where call[i]'s registers must be reloaded (not live in ARs);
where call[i] had done a call8 to call[i+1].
On entry here:
        window rotated to call[i] start point;
        a0-a7 are undefined, must be reloaded with call[i].reg[0..7];
        a8-a15 must be preserved (they are call[i+1].reg[0..7]);
        a9 is call[i+1]'s stack pointer.
--------------------------------------------------------------------------------
*/

    .org    fun_rtos_vector+0xC0
    .global fun_rtos_WindowUnderflow8
fun_rtos_WindowUnderflow8:

    l32e    a0, a9, -16     /* restore a0 from call[i+1]'s stack frame */
    l32e    a1, a9, -12     /* restore a1 from call[i+1]'s stack frame */
    l32e    a2, a9,  -8     /* restore a2 from call[i+1]'s stack frame */
    l32e    a7, a1, -12     /* a7 <- call[i-1]'s sp
                               (used to find end of call[i]'s frame) */
    l32e    a3, a9,  -4     /* restore a3 from call[i+1]'s stack frame */
    l32e    a4, a7, -32     /* restore a4 from call[i]'s stack frame */
    l32e    a5, a7, -28     /* restore a5 from call[i]'s stack frame */
    l32e    a6, a7, -24     /* restore a6 from call[i]'s stack frame */
    l32e    a7, a7, -20     /* restore a7 from call[i]'s stack frame */
    rfwu

/*
--------------------------------------------------------------------------------
Window Overflow Exception for Call12

Invoked if a call[i] referenced a register (a4-a15)
that contains data from ancestor call[j];
call[j] had done a call12 to call[j+1].
On entry here:
    window rotated to call[j] start point;
        a0-a11 are registers to be saved;
        a12-a15 must be preserved;
        a13 is call[j+1]'s stack pointer.
--------------------------------------------------------------------------------
*/

    .org    fun_rtos_vector+0x100
    .global fun_rtos_WindowOverflow12
fun_rtos_WindowOverflow12:

    s32e    a0,  a13, -16   /* save a0 to call[j+1]'s stack frame */
    l32e    a0,  a1,  -12   /* a0 <- call[j-1]'s sp
                               (used to find end of call[j]'s frame) */
    s32e    a1,  a13, -12   /* save a1 to call[j+1]'s stack frame */
    s32e    a2,  a13,  -8   /* save a2 to call[j+1]'s stack frame */
    s32e    a3,  a13,  -4   /* save a3 to call[j+1]'s stack frame */
    s32e    a4,  a0,  -48   /* save a4 to end of call[j]'s stack frame */
    s32e    a5,  a0,  -44   /* save a5 to end of call[j]'s stack frame */
    s32e    a6,  a0,  -40   /* save a6 to end of call[j]'s stack frame */
    s32e    a7,  a0,  -36   /* save a7 to end of call[j]'s stack frame */
    s32e    a8,  a0,  -32   /* save a8 to end of call[j]'s stack frame */
    s32e    a9,  a0,  -28   /* save a9 to end of call[j]'s stack frame */
    s32e    a10, a0,  -24   /* save a10 to end of call[j]'s stack frame */
    s32e    a11, a0,  -20   /* save a11 to end of call[j]'s stack frame */
    rfwo                    /* rotates back to call[i] position */

/*
--------------------------------------------------------------------------------
Window Underflow Exception for Call12

Invoked by RETW returning from call[i+1] to call[i]
where call[i]'s registers must be reloaded (not live in ARs);
where call[i] had done a call12 to call[i+1].
On entry here:
        window rotated to call[i] start point;
        a0-a11 are undefined, must be reloaded with call[i].reg[0..11];
        a12-a15 must be preserved (they are call[i+1].reg[0..3]);
        a13 is call[i+1]'s stack pointer.
--------------------------------------------------------------------------------
*/

    .org fun_rtos_vector+0x140
    .global fun_rtos_WindowUnderflow12
fun_rtos_WindowUnderflow12:

    l32e    a0,  a13, -16   /* restore a0 from call[i+1]'s stack frame */
    l32e    a1,  a13, -12   /* restore a1 from call[i+1]'s stack frame */
    l32e    a2,  a13,  -8   /* restore a2 from call[i+1]'s stack frame */
    l32e    a11, a1,  -12   /* a11 <- call[i-1]'s sp
                               (used to find end of call[i]'s frame) */
    l32e    a3,  a13,  -4   /* restore a3 from call[i+1]'s stack frame */
    l32e    a4,  a11, -48   /* restore a4 from end of call[i]'s stack frame */
    l32e    a5,  a11, -44   /* restore a5 from end of call[i]'s stack frame */
    l32e    a6,  a11, -40   /* restore a6 from end of call[i]'s stack frame */
    l32e    a7,  a11, -36   /* restore a7 from end of call[i]'s stack frame */
    l32e    a8,  a11, -32   /* restore a8 from end of call[i]'s stack frame */
    l32e    a9,  a11, -28   /* restore a9 from end of call[i]'s stack frame */
    l32e    a10, a11, -24   /* restore a10 from end of call[i]'s stack frame */
    l32e    a11, a11, -20   /* restore a11 from end of call[i]'s stack frame */
    rfwu


    .macro vector offset,target,excsave
    .org fun_rtos_vector+\offset
    wsr a0,\excsave
    movi a0,\target
    jx a0
    .endm
    vector 0x180,fun_rtos_level2,EXCSAVE2
    vector 0x1c0,fun_rtos_level3,EXCSAVE3
    vector 0x200,fun_rtos_level4,EXCSAVE4
    vector 0x240,fun_rtos_level5,EXCSAVE5
    vector 0x280,fun_rtos_level6,EXCSAVE6
    vector 0x2c0,fun_rtos_level7,EXCSAVE7
    vector 0x300,fun_rtos_user,EXCSAVE1
    vector 0x340,fun_rtos_user,EXCSAVE1
    vector 0x3c0,fun_rtos_double_exception,EXCSAVE1
    .org fun_rtos_vector+0x400
fun_rtos_user:
    rsr a0,EXCCAUSE
    beqi a0,4,fun_rtos_level1
    beqi a0,5,fun_rtos_alloca_jump
    j fun_rtos_fault
fun_rtos_alloca_jump:
    j fun_rtos_alloca
    .macro save_entry level,pc,ps,excsave
    /* Levels 2..7 arrive with EXCM clear and only their own level masked, so
     * raise INTLEVEL to 15 before touching a1; EPC/EPS already hold return state. */
    .if \level >= 2
    movi a0,0x3f
    wsr a0,PS
    rsync
    .endif
    movi a0,FUN_XT_FRAME_BYTES
    sub a1,a1,a0
    s32i a2,a1,FUN_XT_AR+8
    add a2,a1,a0
    s32i a2,a1,FUN_XT_AR+4
    rsr a0,\ps
    s32i a0,a1,FUN_XT_PS
    .if \level < 2
    movi a0,0x3f
    wsr a0,PS
    rsync
    .endif
    .irp n,3,4,5,6,7,8,9,10,11,12,13,14,15
    s32i a\n,a1,FUN_XT_AR+4*\n
    .endr
    rsr a0,\excsave
    s32i a0,a1,FUN_XT_AR
    rsr a0,\pc
    s32i a0,a1,FUN_XT_PC
    movi a0,\level
    s32i a0,a1,FUN_XT_LEVEL
    j fun_rtos_save
    .endm
fun_rtos_double_exception:
    /* DEPC belongs to the second fault. The interrupted SP may be invalid,
     * so no store may use it before installing this fixed emergency frame. */
    wsr a1,EXCSAVE2
    movi a1,fun_rtos_emergency_frame
    rsr a0,PS
    s32i a0,a1,FUN_XT_PS
    movi a0,0x3f
    wsr a0,PS
    rsync
    .irp n,2,3,4,5,6,7,8,9,10,11,12,13,14,15
    s32i a\n,a1,FUN_XT_AR+4*\n
    .endr
    rsr a0,EXCSAVE1
    s32i a0,a1,FUN_XT_AR
    rsr a0,EXCSAVE2
    s32i a0,a1,FUN_XT_AR+4
    rsr a0,DEPC
    s32i a0,a1,FUN_XT_PC
    rsr a0,EPC1
    s32i a0,a1,28
    movi a0,8
    s32i a0,a1,FUN_XT_LEVEL
    j fun_rtos_save
fun_rtos_fault:
    save_entry 0,EPC1,PS,EXCSAVE1
fun_rtos_level1:
    save_entry 1,EPC1,PS,EXCSAVE1
fun_rtos_level2:
    save_entry 2,EPC2,EPS2,EXCSAVE2
fun_rtos_level3:
    save_entry 3,EPC3,EPS3,EXCSAVE3
fun_rtos_level4:
    save_entry 4,EPC4,EPS4,EXCSAVE4
fun_rtos_level5:
    save_entry 5,EPC5,EPS5,EXCSAVE5
fun_rtos_level6:
    save_entry 6,EPC6,EPS6,EXCSAVE6
fun_rtos_level7:
    save_entry 7,EPC7,EPS7,EXCSAVE7
fun_rtos_save:
    rsr a0,EXCCAUSE
    s32i a0,a1,20
    rsr a0,EXCVADDR
    s32i a0,a1,24
    rsr a0,WINDOWBASE
    s32i a0,a1,FUN_XT_WB
    rsr a0,WINDOWSTART
    s32i a0,a1,FUN_XT_WS
    movi a0,0x3f /* UM, EXCM, INTLEVEL15; WOE off */
    wsr a0,PS
    rsync
    wsr a1,EXCSAVE1
    /* Four groups of sixteen physical registers; group zero is saved above.
     * Save scratch registers before fetching the frame pointer from EXCSAVE. */
    .irp group,1,2,3
    rotw 4
    wsr a0,EXCSAVE2
    wsr a1,EXCSAVE3
    rsr a0,EXCSAVE1
    .irp n,2,3,4,5,6,7,8,9,10,11,12,13,14,15
    s32i a\n,a0,FUN_XT_AR+64*\group+4*\n
    .endr
    rsr a2,EXCSAVE2
    s32i a2,a0,FUN_XT_AR+64*\group
    rsr a2,EXCSAVE3
    s32i a2,a0,FUN_XT_AR+64*\group+4
    .endr
    rotw 4
    rsr a1,EXCSAVE1
#if defined(ESP32FUN_ESP32S3)
    rsr a3,CPENABLE
    s32i a3,a1,320+16
    movi a4,9
    or a3,a3,a4
    wsr a3,CPENABLE
    rsync
    .irp idx,0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15
    ssi f\idx,a1,320+32+4*\idx
    .endr
    rur.FCR a3
    s32i a3,a1,320+96
    rur.FSR a3
    s32i a3,a1,320+100
    rur.THREADPTR a3
    s32i a3,a1,320+104
    rsr.ACCLO a3
    s32i a3,a1,320+108
    rsr.ACCHI a3
    s32i a3,a1,320+112
    rsr.BR a3
    s32i a3,a1,320+116
    rsr.SCOMPARE1 a3
    s32i a3,a1,320+120
    rsr.M0 a3
    s32i a3,a1,320+124
    rsr.M1 a3
    s32i a3,a1,320+128
    rsr.M2 a3
    s32i a3,a1,320+132
    rsr.M3 a3
    s32i a3,a1,320+136
    rsr.LBEG a3
    s32i a3,a1,320+140
    rsr.LEND a3
    s32i a3,a1,320+144
    rsr.LCOUNT a3
    s32i a3,a1,320+148
    rsr.SAR a3
    s32i a3,a1,320+152
    rur.ACCX_0 a3
    s32i a3,a1,320+160
    rur.ACCX_1 a3
    s32i a3,a1,320+164
    rur.QACC_H_0 a3
    s32i a3,a1,320+168
    rur.QACC_H_1 a3
    s32i a3,a1,320+172
    rur.QACC_H_2 a3
    s32i a3,a1,320+176
    rur.QACC_H_3 a3
    s32i a3,a1,320+180
    rur.QACC_H_4 a3
    s32i a3,a1,320+184
    rur.QACC_L_0 a3
    s32i a3,a1,320+188
    rur.QACC_L_1 a3
    s32i a3,a1,320+192
    rur.QACC_L_2 a3
    s32i a3,a1,320+196
    rur.QACC_L_3 a3
    s32i a3,a1,320+200
    rur.QACC_L_4 a3
    s32i a3,a1,320+204
    rur.SAR_BYTE a3
    s32i a3,a1,320+208
    rur.FFT_BIT_WIDTH a3
    s32i a3,a1,320+212
    movi a4,320+224
    add a4,a1,a4
    ee.st.ua_state.ip a4,0
    movi a4,320+240
    add a4,a1,a4
    st.qr q0,a4,0
    st.qr q1,a4,16
    st.qr q2,a4,32
    st.qr q3,a4,48
    st.qr q4,a4,64
    st.qr q5,a4,80
    st.qr q6,a4,96
    st.qr q7,a4,112
#else
#if defined(ESP32FUN_ESP32)
    rsr a3,CPENABLE
    s32i a3,a1,320+16
    movi a4,1
    or a3,a3,a4
    wsr a3,CPENABLE
    rsync
    .irp idx,0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15
    ssi f\idx,a1,320+32+4*\idx
    .endr
    rur.FCR a3
    s32i a3,a1,320+96
    rur.FSR a3
    s32i a3,a1,320+100
    rur.THREADPTR a3
    s32i a3,a1,320+104
    rsr.ACCLO a3
    s32i a3,a1,320+108
    rsr.ACCHI a3
    s32i a3,a1,320+112
    rsr.BR a3
    s32i a3,a1,320+116
    rsr.SCOMPARE1 a3
    s32i a3,a1,320+120
    rsr.M0 a3
    s32i a3,a1,320+124
    rsr.M1 a3
    s32i a3,a1,320+128
    rsr.M2 a3
    s32i a3,a1,320+132
    rsr.M3 a3
    s32i a3,a1,320+136
    rsr.LBEG a3
    s32i a3,a1,320+140
    rsr.LEND a3
    s32i a3,a1,320+144
    rsr.LCOUNT a3
    s32i a3,a1,320+148
    rsr.SAR a3
    s32i a3,a1,320+152
#else
    rur.THREADPTR a3
    s32i a3,a1,320+24
    rsr.SAR a3
    s32i a3,a1,320+28
#endif
#endif
    /* All task registers now reside in its frame. Use fresh ISR windows.
     * Main's reserved stack becomes dedicated ISR storage after scheduler start. */
    l32i a3,a1,FUN_XT_LEVEL
    beqi a3,8,3f
    movi a2,fun_rtos_nesting
    l32i a2,a2,0
    bnez a2,1f
3:  movi a2,__stack_top
    j 2f
1:  addi a2,a1,-16
2:  wsr a2,EXCSAVE2
    movi a2,0
    wsr a2,WINDOWBASE
    movi a2,1
    wsr a2,WINDOWSTART
    rsync
    rsr a1,EXCSAVE2
    rsr a6,EXCSAVE1
    l32i a7,a6,FUN_XT_LEVEL
    movi a2,0x4002f
    wsr a2,PS
    rsync
    call4 fun_rtos_xtensa_dispatch
    rsil a2,15
    mov a1,a6
    j fun_rtos_restore
    .global fun_rtos_start_first
fun_rtos_start_first:
    rsil a2,15
    /* No C frames may remain live when poisoning the abandoned main stack. */
    movi a2,__stack_top-FUN_RTOS_ISR_STACK_BYTES
    movi a3,__stack_top
    movi a4,0xa5a5a5a5
1:  s32i a4,a2,0
    addi a2,a2,4
    bltu a2,a3,1b
    movi a2,pxCurrentTCB
    l32i a2,a2,0
    l32i a1,a2,0
fun_rtos_restore:
    movi a2,0x3f
    wsr a2,PS
    rsync
#if defined(ESP32FUN_ESP32S3)
    rsr a3,CPENABLE
    movi a4,9
    or a3,a3,a4
    wsr a3,CPENABLE
    rsync
    l32i a3,a1,320+160
    wur.ACCX_0 a3
    l32i a3,a1,320+164
    wur.ACCX_1 a3
    l32i a3,a1,320+168
    wur.QACC_H_0 a3
    l32i a3,a1,320+172
    wur.QACC_H_1 a3
    l32i a3,a1,320+176
    wur.QACC_H_2 a3
    l32i a3,a1,320+180
    wur.QACC_H_3 a3
    l32i a3,a1,320+184
    wur.QACC_H_4 a3
    l32i a3,a1,320+188
    wur.QACC_L_0 a3
    l32i a3,a1,320+192
    wur.QACC_L_1 a3
    l32i a3,a1,320+196
    wur.QACC_L_2 a3
    l32i a3,a1,320+200
    wur.QACC_L_3 a3
    l32i a3,a1,320+204
    wur.QACC_L_4 a3
    l32i a3,a1,320+208
    wur.SAR_BYTE a3
    l32i a3,a1,320+212
    wur.FFT_BIT_WIDTH a3
    movi a4,320+224
    add a4,a1,a4
    ee.ld.ua_state.ip a4,0
    movi a4,320+240
    add a4,a1,a4
    ld.qr q0,a4,0
    ld.qr q1,a4,16
    ld.qr q2,a4,32
    ld.qr q3,a4,48
    ld.qr q4,a4,64
    ld.qr q5,a4,80
    ld.qr q6,a4,96
    ld.qr q7,a4,112
    l32i a3,a1,320+108
    wsr.ACCLO a3
    l32i a3,a1,320+112
    wsr.ACCHI a3
    l32i a3,a1,320+116
    wsr.BR a3
    l32i a3,a1,320+120
    wsr.SCOMPARE1 a3
    l32i a3,a1,320+124
    wsr.M0 a3
    l32i a3,a1,320+128
    wsr.M1 a3
    l32i a3,a1,320+132
    wsr.M2 a3
    l32i a3,a1,320+136
    wsr.M3 a3
    l32i a3,a1,320+140
    wsr.LBEG a3
    l32i a3,a1,320+144
    wsr.LEND a3
    l32i a3,a1,320+148
    wsr.LCOUNT a3
    l32i a3,a1,320+152
    wsr.SAR a3
    l32i a3,a1,320+104
    wur.THREADPTR a3
    .irp idx,0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15
    lsi f\idx,a1,320+32+4*\idx
    .endr
    l32i a3,a1,320+96
    wur.FCR a3
    l32i a3,a1,320+100
    wur.FSR a3
    l32i a3,a1,320+16
    wsr a3,CPENABLE
    rsync
#else
#if defined(ESP32FUN_ESP32)
    rsr a3,CPENABLE
    movi a4,1
    or a3,a3,a4
    wsr a3,CPENABLE
    rsync
    l32i a3,a1,320+108
    wsr.ACCLO a3
    l32i a3,a1,320+112
    wsr.ACCHI a3
    l32i a3,a1,320+116
    wsr.BR a3
    l32i a3,a1,320+120
    wsr.SCOMPARE1 a3
    l32i a3,a1,320+124
    wsr.M0 a3
    l32i a3,a1,320+128
    wsr.M1 a3
    l32i a3,a1,320+132
    wsr.M2 a3
    l32i a3,a1,320+136
    wsr.M3 a3
    l32i a3,a1,320+140
    wsr.LBEG a3
    l32i a3,a1,320+144
    wsr.LEND a3
    l32i a3,a1,320+148
    wsr.LCOUNT a3
    l32i a3,a1,320+152
    wsr.SAR a3
    l32i a3,a1,320+104
    wur.THREADPTR a3
    .irp idx,0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15
    lsi f\idx,a1,320+32+4*\idx
    .endr
    l32i a3,a1,320+96
    wur.FCR a3
    l32i a3,a1,320+100
    wur.FSR a3
    l32i a3,a1,320+16
    wsr a3,CPENABLE
    rsync
#else
    l32i a3,a1,320+24
    wur.THREADPTR a3
    l32i a3,a1,320+28
    wsr.SAR a3
#endif
#endif
    /* Keep PS.INTLEVEL at 15 across EXCSAVE5/EPC5/EPS5 use and return via
     * RFI 5, which restores the task's PS and PC atomically without unmasking
     * levels 1..5 or colliding with XCHAL_DEBUGLEVEL (level 6 JTAG/OCD). */
    l32i a2,a1,FUN_XT_PC
    wsr a2,EPC5
    l32i a2,a1,FUN_XT_PS
    movi a3,-17
    and a2,a2,a3 /* RFI does not clear EXCM; clear bit 4 saved by level-1 entry */
    wsr a2,EPS5
    l32i a2,a1,FUN_XT_WS
    wsr a2,WINDOWSTART
    l32i a2,a1,FUN_XT_WB
    wsr a1,EXCSAVE5
    wsr a2,WINDOWBASE
    rsync
    /* Restore group zero last, so its scratch a0/a1 survive the final ROTW. */
    .irp group,1,2,3,0
    rotw 4
    rsr a0,EXCSAVE5
    .irp n,2,3,4,5,6,7,8,9,10,11,12,13,14,15
    l32i a\n,a0,FUN_XT_AR+64*\group+4*\n
    .endr
    l32i a1,a0,FUN_XT_AR+64*\group+4
    l32i a0,a0,FUN_XT_AR+64*\group
    .endr
    rfi 5
    .global fun_rtos_xtensa_bootstrap
fun_rtos_xtensa_bootstrap:
    /* No caller frame: initial task owns this canonical window. */
    mov a6,a3
    callx4 a2
    call4 fun_rtos_task_returned
1:  j 1b
    .global fun_rtos_asm_stack_bytes
    .set fun_rtos_asm_stack_bytes,FUN_RTOS_ISR_STACK_BYTES
    .global fun_rtos_isr_stack
    .set fun_rtos_isr_stack,__stack_top-FUN_RTOS_ISR_STACK_BYTES
    .section .note.GNU-stack,"",@progbits
