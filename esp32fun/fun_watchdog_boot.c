/* SPDX-License-Identifier: MIT */
#include "esp32fun.h"
#include "fun_watchdog_boot.h"
#include "targets/watchdog_native.h"
#ifndef FUN_WDT_READ
#define FUN_WDT_READ(a) (*(volatile uint32_t *)(uintptr_t)(a))
#define FUN_WDT_WRITE(a,v) (*(volatile uint32_t *)(uintptr_t)(a)=(uint32_t)(v))
#endif
static fun_watchdog_native native;
static fun_watchdog_backend backend;
static fun_watchdog_boot_status status;
static const uint32_t bases[]=FUN_WDT_BASES,bus_clocks[]=FUN_WDT_BUS_CLOCKS,bus_masks[]=FUN_WDT_BUS_MASKS;
static const uint32_t resets[]=FUN_WDT_RESETS,reset_masks[]=FUN_WDT_RESET_MASKS;
static int startup_only(void *unused){(void)unused;return 0;}
static void fail(int error) __attribute__((noreturn));
static void fail(int error){status.error=error;fun_reset();}
void fun_watchdog_boot_capture(void)
{
    const fun_watchdog_boot_config *p=&fun_watchdog_boot_policy;
    if(p->timeout_us<1000u || p->require_inherited>1u)fail(FUN_RUNTIME_INVALID);
    int result=fun_watchdog_native_prepare(&native,p->group,p->input_hz,p->poll_budget,startup_only,0,&backend);
    if(result)fail(result);
    /* Register access may be gated even with a functional WDT clock. Refuse a
     * group held in reset, then enable only this group's register bus before
     * inspecting EN. Do not reset the group or change its functional clock. */
    if(FUN_WDT_READ(resets[p->group])&reset_masks[p->group])fail(FUN_RUNTIME_STATE);
    uint32_t address=bus_clocks[p->group],mask=bus_masks[p->group],got=FUN_WDT_READ(address);
    if((got&mask)!=mask){
        FUN_WDT_WRITE(address,got|mask);
        uint32_t budget=p->poll_budget;
        while((FUN_WDT_READ(address)&mask)!=mask)if(!--budget)fail(FUN_RUNTIME_TIMEOUT);
    }
    status.inherited=(FUN_WDT_READ(bases[p->group]+FUN_WDT_WDTCONFIG0)&FUN_WDT_ENABLE)!=0;
    status.timeout_us=p->timeout_us;
    if(p->require_inherited && !status.inherited)fail(FUN_RUNTIME_STATE);
}
int fun_watchdog_boot_preserve(unsigned group)
{ return status.inherited && group==fun_watchdog_boot_policy.group; }
void fun_watchdog_boot_enter(void)
{
    uint32_t actual=0;
    int result=status.inherited ? fun_watchdog_native_adopt(&native,status.timeout_us) :
        backend.arm(backend.context,status.timeout_us,&actual);
    if(result)fail(result);
    if(!status.inherited && actual!=status.timeout_us)fail(FUN_RUNTIME_STATE);
    status.active=1;
    fun_watchdog_boot_before_console();
}
fun_watchdog_boot_status fun_watchdog_boot_get_status(void){return status;}
int fun_watchdog_boot_confirm(void)
{
    if(!status.active)return FUN_RUNTIME_STATE;
    int result=backend.disarm(backend.context);
    if(!result)status.active=0;
    else status.error=result;
    return result;
}
void __attribute__((weak)) fun_watchdog_boot_before_console(void){}
