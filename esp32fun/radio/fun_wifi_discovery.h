/* SPDX-License-Identifier: MIT */
/* Small passive-discovery policy for an external MAC/PHY. This header does
 * not tune a radio, send probes, retain BSS candidates or join a network. */
#ifndef FUN_WIFI_DISCOVERY_H
#define FUN_WIFI_DISCOVERY_H
#include "fun_wifi_station.h"
#define FUN_WIFI_SCAN_CHANNEL_MASK 0x1fffu
/*0 means eligible; negative means skip. The caller's immutable station
 * config and parsed BSS remain caller-owned and unchanged. Pass the ACTUAL
 * receive channel, then call join only after success. Incompatible same-SSID
 * advertisements must not enter join and poison the live station state. */
static inline int fun_wifi_discovery_match(const fun_wifi_station_config *config,
    const fun_wifi_bss *bss,unsigned physical_channel)
{
    if(!bss||physical_channel<1u||physical_channel>13u||bss->channel!=physical_channel)return FUN_RADIO_INVALID;
    return fun_wifi_station_compatible(config,bss);
}
/* Mask bit(channel-1) represents channels1..13. Caller selects the channels
 * appropriate for its hardware/regulatory configuration; no default is
 * silently added. Current0=not started,14=exhausted. No automatic wrap. */
typedef struct {uint16_t mask;uint8_t channel;} fun_wifi_scan_channels;
static inline int fun_wifi_scan_channels_init(fun_wifi_scan_channels *out,uint32_t mask)
{
    if(!out||!mask||(mask&~FUN_WIFI_SCAN_CHANNEL_MASK))return FUN_RADIO_INVALID;
    fun_wifi_scan_channels next={(uint16_t)mask,0};*out=next;return 0;
}
/* Return1..13,0=end,negative=invalid. Calling next before first is allowed. */
static inline int fun_wifi_scan_channels_next(fun_wifi_scan_channels *cursor)
{
    if(!cursor||!cursor->mask||(cursor->mask&~FUN_WIFI_SCAN_CHANNEL_MASK)||cursor->channel>14u)return FUN_RADIO_INVALID;
    for(unsigned channel=(unsigned)cursor->channel+1u;channel<=13u;++channel)
        if(cursor->mask&(1u<<(channel-1u))){cursor->channel=(uint8_t)channel;return (int)channel;}
    cursor->channel=14;return 0;
}
static inline int fun_wifi_scan_channels_first(fun_wifi_scan_channels *cursor)
{
    if(!cursor||!cursor->mask||(cursor->mask&~FUN_WIFI_SCAN_CHANNEL_MASK))return FUN_RADIO_INVALID;
    cursor->channel=0;return fun_wifi_scan_channels_next(cursor);
}
#endif
