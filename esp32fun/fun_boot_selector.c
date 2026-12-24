/* SPDX-License-Identifier: MIT */
#include "esp32fun.h"
#include "fun_boot_selector.h"
#include "fun_flash_native.h"
#include "fun_watchdog_boot.h"
#include "fun_retained.h"
#include "targets/boot_memory.h"
#include "targets/boot_sram.h"
#include "targets/boot_selector_startup.h"
#define BUDGET 2000000u
#define BOOT_IO_BUDGET_BASE 4000000u
#define BOOT_IO_POLLS_PER_BYTE 64u
static fun_boot_update updater;
static fun_flash_native native;
static fun_flash_backend backend;
static fun_watchdog_native watchdog;
static fun_watchdog_backend watchdog_backend;
static fun_boot_image_policy policy;
static const fun_boot_selector_config *configuration;
volatile fun_boot_handoff fun_boot_mailbox;
volatile uint32_t fun_boot_epoch[2] __attribute__((section(".noinit")));
static uint8_t input[256];
static int32_t last_result;
static int main_only(void *unused){(void)unused;return 0;}
static int arm(uint32_t period)
{
    uint32_t actual=0;int r=watchdog_backend.arm(&watchdog,period,&actual);
    return r ? r:actual==period ? 0:FUN_RUNTIME_STATE;
}
static void fatal(void){fun_reset();}
static void await_watchdog(void){for(;;)__asm__ volatile("nop");}
static void stop_guard(void){if(watchdog.owned && watchdog_backend.disarm(&watchdog))fatal();}
static void status(char op,int result)
{
    fun_boot_update_status s={.confirmed=FUN_BOOT_SLOT_NONE,.candidate=FUN_BOOT_SLOT_NONE};
    int queried=updater.configured ? fun_boot_update_get_status(&updater,&s):FUN_RUNTIME_STATE;
    fun_printf("UPD %c build=%s epoch=%u rc=%d ready=%u active=%u received=%u total=%u phase=%u confirmed=%u candidate=%u seq_lo=%u seq_hi=%u open=%u query=%d\n",
        op,FUN_BUILD_ID,(unsigned)fun_boot_epoch[0],result,(unsigned)s.ready,(unsigned)s.active,(unsigned)s.received,(unsigned)s.total,(unsigned)s.phase,(unsigned)s.confirmed,(unsigned)s.candidate,
        (unsigned)s.sequence,(unsigned)(s.sequence>>32),(unsigned)native.opened,queried);
}
static int open_updater(void)
{
    if(native.opened)return FUN_RUNTIME_BUSY;
    native=(fun_flash_native){0};updater=(fun_boot_update){0};backend=(fun_flash_backend){0};
    int r=fun_flash_native_open(&native,0,65536,&backend);uint32_t budget=BUDGET;
    if(!r)r=fun_boot_update_init(&updater,&backend,fun_flash_native_protect,configuration->reference_capacity,
        &policy,3,256,512,&budget);
    return r;
}
static int close_updater(void)
{
    uint32_t budget=BUDGET;int r=fun_boot_sram_sync(&budget);
    if(!r && updater.configured){
        if(updater.active)r=fun_boot_update_abort(&updater,&budget);
        if(!r)r=fun_boot_update_deinit(&updater,&budget);
    }
    if(!r && native.opened)r=fun_flash_native_close(&native,BUDGET);
    return r;
}
static void settle_command(int result)
{
    if(!result)return;
    uint32_t budget=BUDGET;
    if(fun_boot_sram_sync(&budget))await_watchdog();
    if(native.opened && (!backend.sync || backend.sync(backend.context,&budget)))await_watchdog();
}
static uint32_t boot_io_budget(void)
{
    uint64_t scaled=(uint64_t)BOOT_IO_BUDGET_BASE+(uint64_t)policy.max_image_bytes*BOOT_IO_POLLS_PER_BYTE;
    return scaled>UINT32_MAX ? UINT32_MAX:(uint32_t)scaled;
}
static int boot(void)
{
    fun_boot_handoff_invalidate(&fun_boot_mailbox);
    fun_boot_choice ticket={0};uint32_t budget=BUDGET;
    int r=fun_boot_sram_sync(&budget);
    if(!r){budget=boot_io_budget();r=fun_boot_update_select(&updater,&ticket,&budget);}
    fun_boot_writer writer={fun_boot_sram_write,0};
    if(!r){budget=boot_io_budget();r=fun_boot_update_load(&updater,&ticket,&writer,&budget);}
    if(!r)r=fun_boot_handoff_publish(&fun_boot_mailbox,&ticket,policy.memory_id);
    if(!r)r=close_updater();
    if(r){fun_boot_handoff_invalidate(&fun_boot_mailbox);return r;}
    /* Print before switching from the 60 s command guard to the signed trial
     * timeout so serial latency cannot consume a short trial window. */
    fun_printf("UPD ENTER slot=%u trial=%u seq_lo=%u seq_hi=%u entry=%u epoch=%u\n",(unsigned)ticket.slot,(unsigned)ticket.trial,
        (unsigned)ticket.sequence,(unsigned)(ticket.sequence>>32),(unsigned)ticket.entry,(unsigned)fun_boot_epoch[0]);
    /* Stop the command guard only after all flash work settled and closed.
     * Start the exact signed trial period; application startup must adopt it. */
    stop_guard();r=arm(configuration->trial_timeout_us);if(r)fatal();
#if FUN_ARCH_XTENSA
    __asm__ volatile("memw;isync;rsync":::"memory");
#else
    __asm__ volatile("fence rw,rw;fence.i":::"memory");
#endif
    ((void (*)(void))(uintptr_t)ticket.entry)();fatal();return FUN_RUNTIME_STATE;
}
static int number(const char **p,uint32_t *out)
{
    if(**p<'0' || **p>'9')return 0;
    uint32_t n=0;
    while(**p>='0' && **p<='9'){unsigned digit=(unsigned)(*(*p)++-'0');if(n>(UINT32_MAX-digit)/10)return 0;n=n*10+digit;}
    *out=n;return 1;
}
static int hex_digit(char c)
{return c>='0' && c<='9' ? c-'0':c>='a' && c<='f' ? c-'a'+10:c>='A' && c<='F' ? c-'A'+10:-1;}
static int execute(const char *line)
{
    uint32_t at=0,n=0,crc=0,factory=0,budget=BUDGET;const char *p=line+1;
    switch(line[0]){
    case 'O':return *p ? FUN_RUNTIME_INVALID:open_updater();
    case 'X':return *p ? FUN_RUNTIME_INVALID:close_updater();
    case 'Q':return *p ? FUN_RUNTIME_INVALID:fun_boot_update_rescan(&updater,&budget);
    case 'A':return *p ? FUN_RUNTIME_INVALID:fun_boot_update_abort(&updater,&budget);
    case 'F':if(*p)return FUN_RUNTIME_INVALID;
        budget=boot_io_budget();return fun_boot_update_finish(&updater,&budget);
    case 'J':return *p ? FUN_RUNTIME_INVALID:boot();
    case 'R':
        if(*p)return FUN_RUNTIME_INVALID;
        {int r=close_updater();if(r)return r;stop_guard();fun_reset();}
    case 'I':
        if(*p++!=' ' || !number(&p,&at) || *p++!=' ' || !number(&p,&n) || *p++!=' ' || !number(&p,&factory) || *p)
            return FUN_RUNTIME_INVALID;
        budget=boot_io_budget();
        return fun_boot_update_begin(&updater,at,n,factory,&budget);
    case 'W':
        if(*p++!=' ' || !number(&p,&at) || *p++!=' ' || !number(&p,&crc) || *p++!=' ')return FUN_RUNTIME_INVALID;
        while(*p){
            int a=hex_digit(*p++);if(a<0 || !*p || n==256)return FUN_RUNTIME_INVALID;
            int b=hex_digit(*p++);if(b<0)return FUN_RUNTIME_INVALID;input[n++]=(uint8_t)((a<<4)|b);
        }
        return fun_boot_update_write(&updater,at,input,n,crc,&budget);
    default:return FUN_RUNTIME_INVALID;
    }
}
void fun_boot_selector_run(const fun_boot_selector_config *config)
{
    configuration=config;fun_boot_handoff_invalidate(&fun_boot_mailbox);
    uint32_t epoch=fun_boot_epoch[1]==(fun_boot_epoch[0]^UINT32_C(0x65706f63)) && fun_boot_epoch[0]!=UINT32_MAX ? fun_boot_epoch[0]+1:1;
    fun_boot_epoch[1]=0;fun_boot_epoch[0]=epoch;fun_boot_epoch[1]=epoch^UINT32_C(0x65706f63);
    /* P4: push the epoch out of the write-back L1 so a watchdog/software reset keeps it. */
    (void)fun_retained_writeback(fun_boot_epoch,sizeof(fun_boot_epoch));
    if(!config || !config->keys || !config->key_count || config->key_count>4 || config->autoboot_us>1000000 ||
       fun_watchdog_boot_policy.require_inherited || fun_watchdog_boot_policy.group!=FUN_TIMER_GROUPS-1 ||
       fun_watchdog_boot_policy.input_hz!=config->input_hz || fun_watchdog_boot_policy.timeout_us!=60000000u)fatal();
    const fun_flash_layout *layout=fun_flash_reference_layout(config->reference_capacity);if(!layout)fatal();
    policy=fun_boot_target_policy(config->keys,config->key_count,layout->partitions[1].size,
        config->minimum_version,config->maximum_version,config->input_hz,config->trial_timeout_us);
    int r=fun_boot_selector_prepare_flash();
    if(!r)r=open_updater();
    last_result=r;
    if(fun_watchdog_boot_confirm())fatal();
    if(fun_watchdog_native_prepare(&watchdog,FUN_TIMER_GROUPS-1,config->input_hz,1024,main_only,0,&watchdog_backend))fatal();
    fun_printf("UPD HELLO build=%s cpu_mhz=%u mailbox=%u mailbox_bytes=%u autoboot=%u epoch=%u\n",FUN_BUILD_ID,(unsigned)fun_cpu_mhz(),
        (unsigned)(uintptr_t)&fun_boot_mailbox,(unsigned)sizeof(fun_boot_mailbox),(unsigned)config->autoboot_us,(unsigned)epoch);
    status('B',r);
    uint32_t start=fun_cycle_count();uint64_t wait=(uint64_t)config->autoboot_us*fun_cpu_mhz();
    char line[600];unsigned used=0,overflow=0,auto_pending=config->autoboot_us && !r;
    for(;;){
        uint8_t c;
        if(fun_getchar(&c)){
            if(auto_pending && (uint32_t)(fun_cycle_count()-start)>=wait){
                auto_pending=0;
                if(arm(60000000u))fatal();
                r=boot();settle_command(r);stop_guard();last_result=r;status('J',r);
            }
            continue;
        }
        if(c=='\r')continue;
        if(c!='\n'){
            if(used<sizeof(line)-1 && !overflow)line[used++]=(char)c;else overflow=1;
            continue;
        }
        line[used]=0;used=0;auto_pending=0;
        if(overflow){overflow=0;status('E',FUN_RUNTIME_OVERFLOW);continue;}
        if((line[0]=='B' || line[0]=='M') && !line[1]){status(line[0],(int)last_result);continue;}
        if(arm(60000000u))fatal();
        r=execute(line);
        /* A timed-out physical operation must settle before its watchdog can
         * stop. Do not disable the guard and leave an unresponsive controller. */
        settle_command(r);
        stop_guard();last_result=r;status(line[0] ? line[0]:'E',r);
    }
}
