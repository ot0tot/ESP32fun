/*
 * SPDX-FileCopyrightText: 2022-2024 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: Apache-2.0
 */
/*
 * SPDX-FileCopyrightText: 2022-2025 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: Apache-2.0
 */
/*
 * SPDX-FileCopyrightText: 2020-2024 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: Apache-2.0
 */
/*
 * SPDX-FileCopyrightText: 2015-2024 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: Apache-2.0
 */
/*
 * Copyright (c) 2020 Peter Bigot Consulting, LLC
 *
 * SPDX-License-Identifier: Apache-2.0
 */
/* Standalone bounded SPI1 transport. Sequencing and SFDP facts adapted from
 * the attributed sources in docs/runtime/flash-native-registers.json. */
#include "fun_flash_native.h"
#include "targets/flash_native.h"
#if FUN_USE_INTERRUPTS
#include "fun_interrupts.h"
#endif
#ifndef FUN_NATIVE_READ
#define FUN_NATIVE_READ(a) (*(volatile uint32_t *)(uintptr_t)(a))
#define FUN_NATIVE_WRITE(a,v) (*(volatile uint32_t *)(uintptr_t)(a)=(uint32_t)(v))
#endif
#ifndef FUN_NATIVE_SAVE
static uintptr_t native_save(void)
{
    uintptr_t token;
#if defined(__XTENSA__)
    __asm__ volatile("rsil %0,15":"=a"(token)::"memory");return token&15u;
#else
    __asm__ volatile("csrrc %0,mstatus,%1":"=r"(token):"r"(8u):"memory");return token&8u;
#endif
}
static void native_restore(uintptr_t token)
{
#if defined(__XTENSA__)
    uintptr_t current;
    __asm__ volatile("rsr %0,ps":"=a"(current)::"memory");current=(current&~15u)|token;
    __asm__ volatile("wsr %0,ps;rsync"::"a"(current):"memory");
#else
    if(token)__asm__ volatile("csrs mstatus,%0"::"r"(8u):"memory");
    else __asm__ volatile("csrc mstatus,%0"::"r"(8u):"memory");
#endif
}
#define FUN_NATIVE_SAVE() native_save()
#define FUN_NATIVE_RESTORE(t) native_restore(t)
#endif
static fun_flash_native *owner;
static unsigned char owner_mfg;
#ifndef FUN_NATIVE_BARRIER
#if defined(__XTENSA__)
#define FUN_NATIVE_BARRIER() __asm__ volatile("memw":::"memory")
#else
#define FUN_NATIVE_BARRIER() __asm__ volatile("fence iorw,iorw":::"memory")
#endif
#endif
static const uint32_t offsets[10]={FUN_FLASH_ADDR,FUN_FLASH_CTRL,FUN_FLASH_CLOCK,
    FUN_FLASH_USER,FUN_FLASH_USER1,FUN_FLASH_USER2,FUN_FLASH_MOSI,FUN_FLASH_MISO,FUN_FLASH_MISC,FUN_FLASH_EXTRA_SAVE};
#ifndef FUN_NATIVE_CODE_SAFE
extern char __fun_text_start[],__fun_text_end[];
static int code_safe(void)
{
    uintptr_t begin,end;
#ifdef __riscv
    /* Large unified-SRAM images can put text_end just below data/gp. The
     * pinned linker can incorrectly retain a GPREL relaxation after layout
     * changes. Keep these safety bounds as explicit PC-relative addresses. */
    __asm__ volatile(".option push\n.option norelax\nla %0,__fun_text_start\nla %1,__fun_text_end\n.option pop"
        :"=&r"(begin),"=&r"(end));
#else
    begin=(uintptr_t)__fun_text_start;end=(uintptr_t)__fun_text_end;
#endif
    return begin>=FUN_FLASH_CODE_BEGIN && end<=FUN_FLASH_CODE_END && begin<end;
}
#define FUN_NATIVE_CODE_SAFE() code_safe()
#endif
static int guards(void)
{
    if(!FUN_NATIVE_CODE_SAFE())return FUN_RUNTIME_BUSY;
#ifdef FUN_FLASH_ICACHE
    if(FUN_NATIVE_READ(FUN_FLASH_ICACHE)&FUN_FLASH_CACHE_ENABLE_MASK)return FUN_RUNTIME_BUSY;
#endif
#ifdef FUN_FLASH_CACHE_BUS
    if((FUN_NATIVE_READ(FUN_FLASH_CACHE_AUTOLOAD)&1u) ||
       (FUN_NATIVE_READ(FUN_FLASH_CACHE_PRELOAD)&1u))return FUN_RUNTIME_BUSY;
    if(owner && (FUN_NATIVE_READ(FUN_FLASH_CACHE_BUS)&FUN_FLASH_CACHE_BUS_MASK)!=FUN_FLASH_CACHE_BUS_MASK)
        return FUN_RUNTIME_BUSY;
#endif
#ifdef FUN_FLASH_CACHE_FREEZE
    uint32_t freeze=FUN_NATIVE_READ(FUN_FLASH_CACHE_FREEZE);
    if(owner){
        if((freeze&FUN_FLASH_CACHE_FREEZE_ACK)!=FUN_FLASH_CACHE_FREEZE_ACK)return FUN_RUNTIME_BUSY;
    }else if(freeze&(FUN_FLASH_CACHE_FREEZE_EN|FUN_FLASH_CACHE_FREEZE_DONE))return FUN_RUNTIME_BUSY;
    static const uint32_t automatic[]=FUN_FLASH_CACHE_AUTOMATION_REGS;
    for(unsigned i=0;i<sizeof(automatic)/sizeof(automatic[0]);++i)
        if(FUN_NATIVE_READ(automatic[i])&1u)return FUN_RUNTIME_BUSY;
#endif
#ifdef FUN_FLASH_DCACHE
    if(FUN_NATIVE_READ(FUN_FLASH_DCACHE)&FUN_FLASH_CACHE_ENABLE_MASK)return FUN_RUNTIME_BUSY;
#endif
#ifdef FUN_FLASH_CORE1
    if((FUN_NATIVE_READ(FUN_FLASH_CORE1)&3u)==2u)return FUN_RUNTIME_BUSY;
#endif
#ifdef FUN_FLASH_CORE1_CLK
    if(FUN_NATIVE_READ(FUN_FLASH_CORE1_CLK)&FUN_FLASH_CORE1_CLK_MASK)return FUN_RUNTIME_BUSY;
#endif
#ifdef FUN_FLASH_DDR
    if(FUN_NATIVE_READ(FUN_FLASH_DDR)&1u)return FUN_RUNTIME_STATE;
#endif
    if((FUN_NATIVE_READ(FUN_FLASH_EFUSE_CRYPT)&FUN_FLASH_CRYPT_MASK) ||
       (FUN_NATIVE_READ(FUN_FLASH_EFUSE_SECURE)&FUN_FLASH_SECURE_MASK))return FUN_FLASH_PROTECTED;
    return 0;
}
static int in_isr(void *context)
{
    (void)context;
#if FUN_USE_INTERRUPTS
    return fun_irq_in_handler()!=0;
#else
    return 0; /* Main-only application, no interrupt backend enabled. */
#endif
}
static int begin(fun_flash_native *n)
{
    if(!n)return FUN_RUNTIME_INVALID;
    uintptr_t token=FUN_NATIVE_SAVE();int result=FUN_RUNTIME_STATE;
    if(owner==n && n->opened){
        result=guards();
#if defined(FUN_FLASH_REQUIRE_MASKED_MAIN) && !FUN_USE_INTERRUPTS
        if(token&8u)result=FUN_RUNTIME_BUSY;
#endif
        if(!result && (n->busy || in_isr(n)))result=FUN_RUNTIME_BUSY;
        if(!result)n->busy=1;
    }
    FUN_NATIVE_RESTORE(token);return result;
}
static int end(fun_flash_native *n,int result)
{
    uintptr_t token=FUN_NATIVE_SAVE();n->busy=0;FUN_NATIVE_RESTORE(token);return result;
}
static int consume(fun_flash_native *n,uint32_t *budget)
{
    if(!*budget)return FUN_RUNTIME_TIMEOUT;
    --*budget;++n->polls;return 0;
}
static int controller_idle(fun_flash_native *n,uint32_t *budget)
{
    for(;;){
        int result=consume(n,budget);if(result)return result;
        if(!FUN_NATIVE_READ(FUN_FLASH_SPI1+FUN_FLASH_CMD) &&
           !FUN_NATIVE_READ(FUN_FLASH_SPI0+FUN_FLASH_CMD))return 0;
    }
}
/* Buffer length never exceeds 64. Setup is masked, completion polling permits
 * RAM-safe interrupts. Physical controller ownership lasts across all commands. */
static int command(fun_flash_native *n,unsigned opcode,uint32_t address,unsigned address_bits,
                   unsigned dummy,const void *out,void *in,uint32_t length,unsigned pe,uint32_t *budget)
{
    if(length>64u || (out && in))return FUN_RUNTIME_INVALID;
    int result=controller_idle(n,budget);if(result)return result;
    result=consume(n,budget);if(result)return result;
    uintptr_t token=FUN_NATIVE_SAVE();
    uint32_t user=(n->saved[3]&FUN_FLASH_USER_CS_MASK)|FUN_FLASH_USER_COMMAND;
    if(address_bits)user|=FUN_FLASH_USER_ADDRESS;
    if(dummy)user|=FUN_FLASH_USER_DUMMY;
    if(out)user|=FUN_FLASH_USER_MOSI;
    if(in)user|=FUN_FLASH_USER_MISO;
    FUN_NATIVE_WRITE(FUN_FLASH_SPI1+FUN_FLASH_USER,user);
    FUN_NATIVE_WRITE(FUN_FLASH_SPI1+FUN_FLASH_USER1,(address_bits ? (address_bits-1u)<<26 : 0u)|(dummy ? dummy-1u : 0u));
    FUN_NATIVE_WRITE(FUN_FLASH_SPI1+FUN_FLASH_USER2,(7u<<28)|opcode);
#if FUN_FLASH_ADDR_MSB
    if(address_bits && address_bits<32u)
        address=(address<<(32u-address_bits))|(UINT32_MAX>>address_bits);
#endif
    FUN_NATIVE_WRITE(FUN_FLASH_SPI1+FUN_FLASH_ADDR,address);
    FUN_NATIVE_WRITE(FUN_FLASH_SPI1+FUN_FLASH_MOSI,out ? length*8u-1u : 0u);
    FUN_NATIVE_WRITE(FUN_FLASH_SPI1+FUN_FLASH_MISO,in ? length*8u-1u : 0u);
    if(out){
        const unsigned char *p=out;
        for(uint32_t i=0;i<length;i+=4){
            uint32_t word=0;
            for(unsigned j=0;j<4u && i+j<length;++j)word|=(uint32_t)p[i+j]<<(8u*j);
            FUN_NATIVE_WRITE(FUN_FLASH_SPI1+FUN_FLASH_DATA+i,word);
        }
    }
    FUN_NATIVE_BARRIER();
    FUN_NATIVE_WRITE(FUN_FLASH_SPI1+FUN_FLASH_CMD,FUN_FLASH_USR|(pe ? FUN_FLASH_PE : 0u));
    ++n->commands;FUN_NATIVE_RESTORE(token);
    result=controller_idle(n,budget);if(result)return result;
    FUN_NATIVE_BARRIER();
    if(in){
        unsigned char *p=in;
        for(uint32_t i=0;i<length;i+=4){
            uint32_t word=FUN_NATIVE_READ(FUN_FLASH_SPI1+FUN_FLASH_DATA+i);
            for(unsigned j=0;j<4u && i+j<length;++j)p[i+j]=(unsigned char)(word>>(8u*j));
        }
    }
    return 0;
}
static int status(fun_flash_native *n,unsigned char *value,uint32_t *budget)
{ return command(n,0x05,0,0,0,0,value,1,0,budget); }
static int flash_idle(fun_flash_native *n,uint32_t *budget)
{
    for(;;){unsigned char value=0;int result=status(n,&value,budget);if(result)return result;
        if(!(value&1u))return 0;}
}
static uint32_t little_word(const unsigned char *p)
{ return (uint32_t)p[0]|(uint32_t)p[1]<<8|(uint32_t)p[2]<<16|(uint32_t)p[3]<<24; }
static int identify(void *context,fun_flash_geometry *geometry,uint32_t *budget)
{
    fun_flash_native *n=context;int result=begin(n);if(result)return result;
    unsigned char id[4]={0},header[16],table[44];
    result=flash_idle(n,budget);
    if(!result)result=command(n,0x9f,0,0,0,0,id,3,0,budget);
    if(!result)result=command(n,0x5a,0,24,8,0,header,16,0,budget);
    if(!result && (little_word(header)!=0x50444653u || header[5]!=1 || header[7]!=255 ||
        header[6]>15 || header[8]!=0 || header[15]!=255 || header[10]!=1 || header[11]<9 ||
        !id[0] || id[0]==255 || id[2]<16 || id[2]>24))result=FUN_RUNTIME_STATE;
    /* Nonuniform sector maps require an additional region-aware implementation. */
    for(unsigned i=1;!result && i<=header[6];++i){
        unsigned char parameter[8];result=command(n,0x5a,8u+8u*i,24,8,0,parameter,8,0,budget);
        if(!result && parameter[0]==0x81 && parameter[7]==255)result=FUN_RUNTIME_STATE;
    }
    uint32_t page=0,capacity=0;
    if(!result){
        uint32_t pointer=(uint32_t)header[12]|(uint32_t)header[13]<<8|(uint32_t)header[14]<<16;
        if(pointer>0x1000000u-sizeof(table) || (pointer&3u))result=FUN_RUNTIME_STATE;
        else result=command(n,0x5a,pointer,24,8,0,table,header[11]>=11 ? 44u : 36u,0,budget);
    }
    if(!result){
        uint32_t first=little_word(table),density=little_word(table+4);
        uint32_t exponent=density&0x7fffffffu;
        if((first&3u)!=1u || ((first>>8)&255u)!=0x20u || ((first>>17)&3u)>1u ||
            ((density>>31) && (exponent<3 || exponent>27)))result=FUN_RUNTIME_STATE;
        else{
            uint64_t bits=(density>>31) ? UINT64_C(1)<<exponent : (uint64_t)density+1u;
            if(bits%8u || bits/8u!=(UINT64_C(1)<<id[2]))result=FUN_RUNTIME_STATE;
            else capacity=(uint32_t)(bits/8u);
        }
        page=header[11]>=11 ? 1u<<((little_word(table+40)>>4)&15u) : 256u;
        if(page<4u || page>4096u || n->protected_offset>capacity ||
           n->protected_size>capacity-n->protected_offset)result=FUN_RUNTIME_STATE;
    }
    if(!result){
        n->capacity=capacity;n->page_size=page;n->identified=1;owner_mfg=id[0];
        *geometry=(fun_flash_geometry){(uint32_t)id[0]<<16|(uint32_t)id[1]<<8|id[2],
            capacity,page,4096,1,1,n->protected_offset,n->protected_size};
    }
    return end(n,result);
}
#ifndef FUN_NATIVE_BUFFER_SAFE
extern char __fun_data_start[],__noinit_end[],__stack_bottom[],__stack_top[];
static int buffer_safe(const void *buffer,uint32_t length)
{
    uintptr_t p=(uintptr_t)buffer;
    uintptr_t begin,end,stack_begin,stack_end;
#ifdef __riscv
    __asm__ volatile(".option push\n.option norelax\nla %0,__fun_data_start\nla %1,__noinit_end\nla %2,__stack_bottom\nla %3,__stack_top\n.option pop"
        :"=&r"(begin),"=&r"(end),"=&r"(stack_begin),"=&r"(stack_end));
#else
    begin=(uintptr_t)__fun_data_start;end=(uintptr_t)__noinit_end;
    stack_begin=(uintptr_t)__stack_bottom;stack_end=(uintptr_t)__stack_top;
#endif
    return (p>=begin && p<=end && length<=end-p) ||
           (p>=stack_begin && p<=stack_end && length<=stack_end-p);
}
#define FUN_NATIVE_BUFFER_SAFE(p,n) buffer_safe(p,n)
#endif
#if FUN_USE_BOOT_MANAGER
static int write_protected(const fun_flash_native *n,uint32_t address,uint32_t bytes)
{
    if(address<n->protected_offset+n->protected_size && n->protected_offset<address+bytes)return 1;
    for(unsigned i=0;i<n->exclusion_count;++i)
        if(address<n->exclusions[i].offset+n->exclusions[i].size && n->exclusions[i].offset<address+bytes)return 1;
    return 0;
}
int fun_flash_native_protect(void *context,const fun_flash_exclusion *regions,uint32_t count)
{
    fun_flash_native *n=context;
    if(!n || count>2 || (count && (!regions || !FUN_NATIVE_BUFFER_SAFE(regions,count*sizeof(*regions)))))return FUN_RUNTIME_INVALID;
    uintptr_t a=(uintptr_t)n,b=(uintptr_t)regions;
    if(count && (b>UINTPTR_MAX-count*sizeof(*regions) || a>UINTPTR_MAX-sizeof(*n) ||
       !(b+count*sizeof(*regions)<=a || a+sizeof(*n)<=b)))return FUN_RUNTIME_INVALID;
    int result=begin(n);if(result)return result;
    if(!n->identified)return end(n,FUN_RUNTIME_STATE);
    for(unsigned i=0;i<count;++i){
        uint32_t start=regions[i].offset,bytes=regions[i].size;
        if(!bytes || ((start|bytes)&4095u) || start>n->capacity || bytes>n->capacity-start ||
           (start<n->protected_offset+n->protected_size && n->protected_offset<start+bytes))
            return end(n,FUN_RUNTIME_INVALID);
        for(unsigned j=0;j<i;++j)
            if(start<regions[j].offset+regions[j].size && regions[j].offset<start+bytes)return end(n,FUN_RUNTIME_INVALID);
    }
    uintptr_t token=FUN_NATIVE_SAVE();
    for(unsigned i=0;i<count;++i)n->exclusions[i]=regions[i];
    n->exclusion_count=count;FUN_NATIVE_RESTORE(token);
    return end(n,0);
}
#endif
static int valid_range(fun_flash_native *n,uint32_t address,uint32_t length,unsigned writing)
{
    if(!n->identified)return FUN_RUNTIME_STATE;
    if(!length || length>64u || address>n->capacity || length>n->capacity-address)return FUN_RUNTIME_INVALID;
#if FUN_USE_BOOT_MANAGER
    if(writing && write_protected(n,address,length))
#else
    if(writing && address<n->protected_offset+n->protected_size && n->protected_offset<address+length)
#endif
        return FUN_FLASH_PROTECTED;
    return 0;
}
static int read_data(void *context,uint32_t address,void *data,uint32_t length,uint32_t *budget)
{
    fun_flash_native *n=context;int result=begin(n);if(result)return result;
    result=valid_range(n,address,length,0);
    if(!result && !FUN_NATIVE_BUFFER_SAFE(data,length))result=FUN_RUNTIME_INVALID;
    if(!result)result=flash_idle(n,budget);
    if(!result)result=command(n,0x03,address,24,0,0,data,length,0,budget);
    return end(n,result);
}
static int write_enable(fun_flash_native *n,uint32_t *budget)
{
    unsigned char value=0;int result=flash_idle(n,budget);
    if(!result)result=status(n,&value,budget);
    /* Macronix (0xc2) and ISSI (0x9d) keep non-volatile QE in SR1 bit 6 (0x40),
     * not a block-protection bit. */
    uint32_t protect_mask=(owner_mfg==0xc2u || owner_mfg==0x9du) ? 0x3cu : 0x7cu;
    if(!result && (value&protect_mask))return FUN_FLASH_PROTECTED;
    if(!result)result=command(n,0x06,0,0,0,0,0,0,0,budget);
    if(!result)result=status(n,&value,budget);
    if(!result && !(value&2u))result=FUN_FLASH_PROTECTED;
    return result;
}
static int program(void *context,uint32_t address,const void *data,uint32_t length,uint32_t *budget)
{
    fun_flash_native *n=context;int result=begin(n);if(result)return result;
    result=valid_range(n,address,length,1);
    if(!result && (length>n->page_size-address%n->page_size || !FUN_NATIVE_BUFFER_SAFE(data,length)))result=FUN_RUNTIME_INVALID;
    if(!result)result=write_enable(n,budget);
    if(!result)result=command(n,0x02,address,24,0,data,0,length,1,budget);
    if(!result)result=flash_idle(n,budget);
    return end(n,result);
}
static int erase(void *context,uint32_t address,uint32_t length,uint32_t *budget)
{
    fun_flash_native *n=context;int result=begin(n);if(result)return result;
    if(!n->identified)result=FUN_RUNTIME_STATE;
    else if(length!=4096 || (address&4095u) || address>n->capacity || length>n->capacity-address)result=FUN_RUNTIME_INVALID;
#if FUN_USE_BOOT_MANAGER
    else if(write_protected(n,address,length))result=FUN_FLASH_PROTECTED;
#else
    else if(address<n->protected_offset+n->protected_size && n->protected_offset<address+length)result=FUN_FLASH_PROTECTED;
#endif
    if(!result)result=write_enable(n,budget);
    if(!result)result=command(n,0x20,address,24,0,0,0,0,1,budget);
    if(!result)result=flash_idle(n,budget);
    return end(n,result);
}
static int sync_body(fun_flash_native *n,uint32_t *budget)
{
    int result=flash_idle(n,budget);
    if(!result)result=command(n,0x04,0,0,0,0,0,0,0,budget);
    unsigned char value=0;
    if(!result)result=status(n,&value,budget);
    if(!result && (value&3u))result=FUN_FLASH_IO;
    return result;
}
static int sync_device(void *context,uint32_t *budget)
{
    fun_flash_native *n=context;int result=begin(n);if(result)return result;
    return end(n,sync_body(n,budget));
}
int fun_flash_native_open(fun_flash_native *n,uint32_t protected_offset,uint32_t protected_size,fun_flash_backend *backend)
{
    if(!n || !backend || !protected_size || protected_offset>0x1000000u ||
       protected_size>0x1000000u-protected_offset ||
       !FUN_NATIVE_BUFFER_SAFE(n,sizeof(*n)) || !FUN_NATIVE_BUFFER_SAFE(backend,sizeof(*backend)))return FUN_RUNTIME_INVALID;
    if(in_isr(n))return FUN_RUNTIME_BUSY;
    uintptr_t token=FUN_NATIVE_SAVE();int result=guards();
#if defined(FUN_FLASH_REQUIRE_MASKED_MAIN) && !FUN_USE_INTERRUPTS
    if(token&8u)result=FUN_RUNTIME_BUSY;
#endif
    if(!result && (owner || n->opened || n->busy || FUN_NATIVE_READ(FUN_FLASH_SPI1+FUN_FLASH_CMD) ||
        FUN_NATIVE_READ(FUN_FLASH_SPI0+FUN_FLASH_CMD)))result=FUN_RUNTIME_BUSY;
    if(!result){
        *n=(fun_flash_native){0};n->protected_offset=protected_offset;n->protected_size=protected_size;
        for(unsigned i=0;i<10;++i)n->saved[i]=FUN_NATIVE_READ(FUN_FLASH_SPI1+offsets[i]);
        for(unsigned i=0;i<16;++i)n->saved_data[i]=FUN_NATIVE_READ(FUN_FLASH_SPI1+FUN_FLASH_DATA+4u*i);
#ifdef FUN_FLASH_CACHE_BUS
        n->saved_cache_bus=FUN_NATIVE_READ(FUN_FLASH_CACHE_BUS);
        FUN_NATIVE_WRITE(FUN_FLASH_CACHE_BUS,n->saved_cache_bus|FUN_FLASH_CACHE_BUS_MASK);
        FUN_NATIVE_BARRIER();
        if(FUN_NATIVE_READ(FUN_FLASH_SPI0+FUN_FLASH_CMD) || FUN_NATIVE_READ(FUN_FLASH_SPI1+FUN_FLASH_CMD)){
            FUN_NATIVE_WRITE(FUN_FLASH_CACHE_BUS,n->saved_cache_bus);FUN_NATIVE_BARRIER();
            FUN_NATIVE_RESTORE(token);return FUN_RUNTIME_BUSY;
        }
#endif
#ifdef FUN_FLASH_CACHE_FREEZE
        n->saved_cache_freeze=FUN_NATIVE_READ(FUN_FLASH_CACHE_FREEZE);
        if(n->saved_cache_freeze&(FUN_FLASH_CACHE_FREEZE_EN|FUN_FLASH_CACHE_FREEZE_DONE)){
            FUN_NATIVE_WRITE(FUN_FLASH_CACHE_BUS,n->saved_cache_bus);
            FUN_NATIVE_BARRIER();FUN_NATIVE_RESTORE(token);return FUN_RUNTIME_BUSY;
        }
        FUN_NATIVE_WRITE(FUN_FLASH_CACHE_FREEZE,n->saved_cache_freeze|FUN_FLASH_CACHE_FREEZE_EN|FUN_FLASH_CACHE_FREEZE_MODE);
        FUN_NATIVE_BARRIER();
        uint32_t polls=FUN_FLASH_CACHE_FREEZE_POLLS;
        while(polls && (FUN_NATIVE_READ(FUN_FLASH_CACHE_FREEZE)&FUN_FLASH_CACHE_FREEZE_ACK)!=FUN_FLASH_CACHE_FREEZE_ACK){
            --polls;++n->polls;
        }
        if(!polls){
            /* No SPI command has been issued. Freeze enable is software-clearable;
             * cancel this cache-only acquisition and restore the prior bus state. */
            FUN_NATIVE_WRITE(FUN_FLASH_CACHE_FREEZE,n->saved_cache_freeze);
            FUN_NATIVE_BARRIER();FUN_NATIVE_WRITE(FUN_FLASH_CACHE_BUS,n->saved_cache_bus);
            FUN_NATIVE_BARRIER();FUN_NATIVE_RESTORE(token);return FUN_RUNTIME_TIMEOUT;
        }
        if(FUN_NATIVE_READ(FUN_FLASH_SPI0+FUN_FLASH_CMD) || FUN_NATIVE_READ(FUN_FLASH_SPI1+FUN_FLASH_CMD)){
            FUN_NATIVE_WRITE(FUN_FLASH_CACHE_FREEZE,n->saved_cache_freeze);
            FUN_NATIVE_BARRIER();FUN_NATIVE_WRITE(FUN_FLASH_CACHE_BUS,n->saved_cache_bus);
            FUN_NATIVE_BARRIER();FUN_NATIVE_RESTORE(token);return FUN_RUNTIME_BUSY;
        }
#endif
        owner=n;owner_mfg=0;n->opened=1;
        FUN_NATIVE_WRITE(FUN_FLASH_SPI1+FUN_FLASH_CTRL,n->saved[1]&(1u<<21));
        FUN_NATIVE_WRITE(FUN_FLASH_SPI1+FUN_FLASH_CLOCK,FUN_FLASH_CLOCK_VALUE);
        FUN_NATIVE_WRITE(FUN_FLASH_SPI1+FUN_FLASH_MISC,(n->saved[8]&~1u)|FUN_FLASH_CS_DISABLE_MASK);
        *backend=(fun_flash_backend){identify,read_data,program,erase,sync_device,in_isr,n};
    }
    FUN_NATIVE_RESTORE(token);return result;
}
int fun_flash_native_close(fun_flash_native *n,uint32_t budget)
{
    int result=begin(n);if(result)return result;
    result=sync_body(n,&budget);if(result)return end(n,result);
    uintptr_t token=FUN_NATIVE_SAVE();
    for(unsigned i=0;i<16;++i)FUN_NATIVE_WRITE(FUN_FLASH_SPI1+FUN_FLASH_DATA+4u*i,n->saved_data[i]);
    for(unsigned i=0;i<10;++i)FUN_NATIVE_WRITE(FUN_FLASH_SPI1+offsets[i],n->saved[i]);
#ifdef FUN_FLASH_CACHE_FREEZE
    FUN_NATIVE_BARRIER();FUN_NATIVE_WRITE(FUN_FLASH_CACHE_FREEZE,n->saved_cache_freeze);
#endif
#ifdef FUN_FLASH_CACHE_BUS
    FUN_NATIVE_BARRIER();FUN_NATIVE_WRITE(FUN_FLASH_CACHE_BUS,n->saved_cache_bus);
#endif
    FUN_NATIVE_BARRIER();n->opened=0;n->busy=0;owner=0;owner_mfg=0;FUN_NATIVE_RESTORE(token);return 0;
}
