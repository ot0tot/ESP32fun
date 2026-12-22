/*
 * SPDX-FileCopyrightText: 2016-2024 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: Apache-2.0
 */
/* C3 adaptation of the documented WDEV RNG entropy/read-spacing contract in
 * ESP-IDF hw_random.c. No archive linked. Caller must keep RF RX active: the
 * PRNG is not a cryptographic entropy source with the RF source disabled.
 * Source init configures CPU/APB80; a1us delay exceeds16 APB cycles. A simple
 * stuck-word health gate is additional fault detection, not an entropy proof.
 * Full license: ../../../licenses/Apache-2.0.txt. */
#ifndef FUN_C3_RADIO_RANDOM_H
#define FUN_C3_RADIO_RANDOM_H
#include "analog.h"
static inline int fun_c3_radio_random(void *user,uint8_t *out,size_t bytes)
{
    const fun_c3_radio *r=(const fun_c3_radio*)user;
    if(!r || !r->active || !out || bytes>256u)return -2;
    uint32_t previous=LEGACY_READ(0x6003507cu);
    for(size_t i=0;i<bytes;){
        Delay_Us(1);uint32_t word=LEGACY_READ(0x6003507cu);
        if(word==previous || !word || word==0xffffffffu)return -4;
        previous=word;
        for(unsigned j=0;j<4 && i<bytes;++j)out[i++]=(uint8_t)(word>>(8u*j));
    }
    return 0;
}
#endif
