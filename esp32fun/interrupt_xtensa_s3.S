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


/* SPDX-License-Identifier: MIT */
/* S3 ROM C callback entry, main core only. ROM vectors handle GPR windows,
 * SAR and exception return. This frame additionally preserves loop/MAC16,
 * thread/boolean/conditional-store, FPU and CP3 PIE state. All offsets are
 * private to this file; the top 48 bytes remain free for window spills; no SDK headers or assembly macros are included. */
    .section .text.fun_irq_xtensa_entry,"ax",@progbits
    .align 4
    .literal_position
    .global fun_irq_xtensa_entry
    .type fun_irq_xtensa_entry,@function
fun_irq_xtensa_entry:
    entry a1,416
    rsil a3,15
    s32i a3,a1,24
    rsr a3,CPENABLE
    s32i a3,a1,16
    movi a4,9
    or a3,a3,a4
    wsr a3,CPENABLE
    rsync
    .irp idx,0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15
    ssi f\idx,a1,32+4*\idx
    .endr
    rur.FCR a3
    s32i a3,a1,96
    rur.FSR a3
    s32i a3,a1,100
    rur.THREADPTR a3
    s32i a3,a1,104
    rsr.ACCLO a3
    s32i a3,a1,108
    rsr.ACCHI a3
    s32i a3,a1,112
    rsr.BR a3
    s32i a3,a1,116
    rsr.SCOMPARE1 a3
    s32i a3,a1,120
    rsr.M0 a3
    s32i a3,a1,124
    rsr.M1 a3
    s32i a3,a1,128
    rsr.M2 a3
    s32i a3,a1,132
    rsr.M3 a3
    s32i a3,a1,136
    rsr.LBEG a3
    s32i a3,a1,140
    rsr.LEND a3
    s32i a3,a1,144
    rsr.LCOUNT a3
    s32i a3,a1,148
    rsr.SAR a3
    s32i a3,a1,152
    rur.ACCX_0 a3
    s32i a3,a1,160
    rur.ACCX_1 a3
    s32i a3,a1,164
    rur.QACC_H_0 a3
    s32i a3,a1,168
    rur.QACC_H_1 a3
    s32i a3,a1,172
    rur.QACC_H_2 a3
    s32i a3,a1,176
    rur.QACC_H_3 a3
    s32i a3,a1,180
    rur.QACC_H_4 a3
    s32i a3,a1,184
    rur.QACC_L_0 a3
    s32i a3,a1,188
    rur.QACC_L_1 a3
    s32i a3,a1,192
    rur.QACC_L_2 a3
    s32i a3,a1,196
    rur.QACC_L_3 a3
    s32i a3,a1,200
    rur.QACC_L_4 a3
    s32i a3,a1,204
    rur.SAR_BYTE a3
    s32i a3,a1,208
    rur.FFT_BIT_WIDTH a3
    s32i a3,a1,212
    movi a4,224
    add a4,a1,a4
    ee.st.ua_state.ip a4,0
    movi a4,240
    add a4,a1,a4
    st.qr q0,a4,0
    st.qr q1,a4,16
    st.qr q2,a4,32
    st.qr q3,a4,48
    st.qr q4,a4,64
    st.qr q5,a4,80
    st.qr q6,a4,96
    st.qr q7,a4,112
    mov a10,a2
    call8 fun_irq_xtensa_dispatch
    /* Callback may have changed CPENABLE; enable both banks for restore. */
    rsil a3,15
    rsr a3,CPENABLE
    movi a4,9
    or a3,a3,a4
    wsr a3,CPENABLE
    rsync
    l32i a3,a1,160
    wur.ACCX_0 a3
    l32i a3,a1,164
    wur.ACCX_1 a3
    l32i a3,a1,168
    wur.QACC_H_0 a3
    l32i a3,a1,172
    wur.QACC_H_1 a3
    l32i a3,a1,176
    wur.QACC_H_2 a3
    l32i a3,a1,180
    wur.QACC_H_3 a3
    l32i a3,a1,184
    wur.QACC_H_4 a3
    l32i a3,a1,188
    wur.QACC_L_0 a3
    l32i a3,a1,192
    wur.QACC_L_1 a3
    l32i a3,a1,196
    wur.QACC_L_2 a3
    l32i a3,a1,200
    wur.QACC_L_3 a3
    l32i a3,a1,204
    wur.QACC_L_4 a3
    l32i a3,a1,208
    wur.SAR_BYTE a3
    l32i a3,a1,212
    wur.FFT_BIT_WIDTH a3
    movi a4,224
    add a4,a1,a4
    ee.ld.ua_state.ip a4,0
    movi a4,240
    add a4,a1,a4
    ld.qr q0,a4,0
    ld.qr q1,a4,16
    ld.qr q2,a4,32
    ld.qr q3,a4,48
    ld.qr q4,a4,64
    ld.qr q5,a4,80
    ld.qr q6,a4,96
    ld.qr q7,a4,112
    l32i a3,a1,108
    wsr.ACCLO a3
    l32i a3,a1,112
    wsr.ACCHI a3
    l32i a3,a1,116
    wsr.BR a3
    l32i a3,a1,120
    wsr.SCOMPARE1 a3
    l32i a3,a1,124
    wsr.M0 a3
    l32i a3,a1,128
    wsr.M1 a3
    l32i a3,a1,132
    wsr.M2 a3
    l32i a3,a1,136
    wsr.M3 a3
    l32i a3,a1,140
    wsr.LBEG a3
    l32i a3,a1,144
    wsr.LEND a3
    l32i a3,a1,148
    wsr.LCOUNT a3
    l32i a3,a1,152
    wsr.SAR a3
    l32i a3,a1,104
    wur.THREADPTR a3
    .irp idx,0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15
    lsi f\idx,a1,32+4*\idx
    .endr
    l32i a3,a1,96
    wur.FCR a3
    l32i a3,a1,100
    wur.FSR a3
    l32i a3,a1,16
    wsr a3,CPENABLE
    rsync
    /* ROM exception exit restores the interrupted PS. */
    retw
    .size fun_irq_xtensa_entry,.-fun_irq_xtensa_entry
    .section .note.GNU-stack,"",@progbits
