/* SPDX-License-Identifier: MIT */
/* C5 TEE master security mode for the Wi-Fi MAC DMA. TEE_Mn_MODE_CTRL
 * (0x60098000 + 4n) bits1:0 select tee_mode(0) or ree_mode0..2(1..3); bit2
 * locks the entry (field layout: pinned SDK soc/esp32c5/mp tee_reg.h).
 * After a ROM download-mode RAM load masters 1..31 read ree_mode2(3); a normal
 * bootloader start leaves them in tee_mode. In ree_mode2 the Wi-Fi MAC DMA
 * never consumes source RX descriptors (rx_buf_fullcnt 0x600a436c rises,
 * rx_datasuc 0x600a4388 stays 0). M0 (the CPU) is left untouched. */
#ifndef FUN_C5_TEE_MASTER_H
#define FUN_C5_TEE_MASTER_H
#include <stdint.h>
#ifndef FUN_C5_TEE_READ
#define FUN_C5_TEE_READ(a) (*(volatile uint32_t *)(uintptr_t)(a))
#endif
#ifndef FUN_C5_TEE_WRITE
#define FUN_C5_TEE_WRITE(a,v) (*(volatile uint32_t *)(uintptr_t)(a)=(v))
#endif
#define FUN_C5_TEE_MASTERS 32u
typedef struct {uint32_t saved[FUN_C5_TEE_MASTERS];unsigned active;} fun_c5_tee_state;
static inline uint32_t fun_c5_tee_address(unsigned master){return 0x60098000u+4u*master;}
/* Put masters 1..31 in tee_mode. Refuses without writing if any is locked;
 * on a readback mismatch restores what it saved and reports -4. */
static inline int fun_c5_tee_masters_open(fun_c5_tee_state *s)
{
    if(!s||s->active)return -2;
    for(unsigned n=0;n<FUN_C5_TEE_MASTERS;n++){
        s->saved[n]=FUN_C5_TEE_READ(fun_c5_tee_address(n));
        if(n&&(s->saved[n]&4u))return -3;
    }
    s->active=1;
    for(unsigned n=1;n<FUN_C5_TEE_MASTERS;n++)FUN_C5_TEE_WRITE(fun_c5_tee_address(n),s->saved[n]&~3u);
    for(unsigned n=1;n<FUN_C5_TEE_MASTERS;n++)if(FUN_C5_TEE_READ(fun_c5_tee_address(n))&3u){
        for(unsigned k=1;k<FUN_C5_TEE_MASTERS;k++)FUN_C5_TEE_WRITE(fun_c5_tee_address(k),s->saved[k]);
        s->active=0;return -4;
    }
    return 0;
}
static inline int fun_c5_tee_masters_restore(fun_c5_tee_state *s)
{
    if(!s||!s->active)return -2;
    int r=0;
    for(unsigned n=1;n<FUN_C5_TEE_MASTERS;n++){
        FUN_C5_TEE_WRITE(fun_c5_tee_address(n),s->saved[n]);
        if((FUN_C5_TEE_READ(fun_c5_tee_address(n))&7u)!=(s->saved[n]&7u))r=-4;
    }
    if(!r)s->active=0;
    return r;
}
#endif
