/* SPDX-License-Identifier: Apache-2.0 */
/* Source reconstruction of S3 set_pbus_mem / save_pbus_reg from the pinned
 * phy_init.o. Original ELF object has no source opening notice. The command
 * groups and range encodings are initializer constants, not a captured trace.
 * Changes: explicit immutable group lengths, saved-range output, no PHY context.
 * Input/object/license hashes: docs/radio-sources.json.
 * Full license: ../../../licenses/Apache-2.0.txt.
 */
#ifndef FUN_S3_PBUS_INIT_H
#define FUN_S3_PBUS_INIT_H
#include "phy_power.h"
#ifdef ESP32FUN_ESP32S3
/* Each RF sequencer state has a start/end pair in one half of a range
 * register. Six registers describe twelve state-command lists. Commands
 * are written to PBUS RAM at 0x200 + list offset through the staging port. */
typedef struct { uint32_t ranges[6]; unsigned words; } fun_s3_pbus_result;
static inline int fun_s3_pbus_init(fun_s3_pbus_result *out)
{
    if (!out) return -2;
    static const uint32_t on0[4]={0x0709ff,0x1713ff,0xf50000,0xf60000};
    static const uint32_t off0[3]={0x0401ff,0x1801ff,0x1401ff};
    static const uint32_t on1[8]={0x0403ff,0x14f9ff,0x1801ff,0x4801ff,
                                0xf00000,0xf10000,0xf20000,0xf40000};
    static const uint32_t off1[3]={0x14f9ff,0x44ffff,0xf30000};
    static const uint32_t off2[2]={0x4401ff,0x5401ff};
    static const uint32_t on3[4]={0x0709ff,0x1717ff,0xf50000,0xf60000};
    static const uint32_t on4[8]={0x0403ff,0x14f9ff,0x1801ff,0x4831ff,
                                0xf00000,0xf10000,0xf20000,0xf40000};
    static const uint32_t on5[3]={0x14fdff,0x44ffff,0xf30000};
    static const uint32_t *const groups[12]={on0,off0,on1,off0,off1,off2,
                                           on3,off0,on4,off0,on5,off2};
    static const uint8_t lengths[12]={4,3,8,3,3,2,4,3,8,3,3,2};
    unsigned offset=0;
    for (unsigned group=0;group<12;++group) {
        unsigned length=lengths[group], shift=(group&1u)*16u;
        uintptr_t range=0x600060e0u+4u*(group/2u);
        uint32_t bounds=offset+((offset+length-1u)<<8);
        fun_xtensa_update(range,0xffffu<<shift,bounds<<shift);
        for (unsigned i=0;i<length;++i) {
            FX_WRITE(0x600060ccu,groups[group][i]);
            fun_xtensa_update(0x600060c8u,0x0003ff00u,((0x200u+offset+i)&0x3ffu)<<8);
            fun_xtensa_update(0x600060c8u,3u<<16,0);
        }
        offset+=length;
    }
    out->words=offset;
    for (unsigned i=0;i<6;++i) out->ranges[i]=FX_READ(0x600060e0u+4u*i);
    return 0;
}
#endif
#endif
