/*
 * tie.h -- compile-time HAL definitions dependent on CORE & TIE configuration
 *
 *  NOTE:  This header file is not meant to be included directly.
 */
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
/* ESP32 and S2 ROM callbacks. The ROM retains GPR windows and exception return.
 * ESP32 saves FP, loop, MAC16, boolean and conditional-store state; S2 has only
 * THREADPTR and SAR here. The upper 48 frame bytes remain free for window spills. */
#if defined(ESP32FUN_ESP32)
#define FUN_ENTRY_BYTES 208
#elif defined(ESP32FUN_ESP32S2)
#define FUN_ENTRY_BYTES 80
#else
#error "Legacy Xtensa entry requires ESP32 or ESP32-S2"
#endif
    .section .text.fun_irq_xtensa_entry,"ax",@progbits
    .align 4
    .literal_position
    .global fun_irq_xtensa_entry
    .type fun_irq_xtensa_entry,@function
fun_irq_xtensa_entry:
    entry a1,FUN_ENTRY_BYTES
    rsil a3,15
#if defined(ESP32FUN_ESP32)
    rsr a3,CPENABLE
    s32i a3,a1,16
    movi a4,1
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
#else
    rur.THREADPTR a3
    s32i a3,a1,24
    rsr.SAR a3
    s32i a3,a1,28
#endif
    mov a10,a2
    call8 fun_irq_xtensa_dispatch
    rsil a3,15
#if defined(ESP32FUN_ESP32)
    rsr a3,CPENABLE
    movi a4,1
    or a3,a3,a4
    wsr a3,CPENABLE
    rsync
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
#else
    l32i a3,a1,24
    wur.THREADPTR a3
    l32i a3,a1,28
    wsr.SAR a3
#endif
    retw
    .size fun_irq_xtensa_entry,.-fun_irq_xtensa_entry
    .section .note.GNU-stack,"",@progbits
