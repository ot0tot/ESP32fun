/* SPDX-License-Identifier: MIT */
/* Reference facts from targets/flash-layouts.json; not installed automatically. */
#include "fun_flash_layouts.h"
static const fun_flash_layout layouts[]={
    {1,1048576u,7,860160u,{
        {"boot",0u,65536u,FUN_FLASH_BOOT,0,0},
        {"app_a",65536u,393216u,FUN_FLASH_IMAGE,0,0},
        {"app_b",458752u,393216u,FUN_FLASH_IMAGE,0,0},
        {"boot_metadata",851968u,8192u,FUN_FLASH_METADATA,0,0},
        {"settings",860160u,16384u,FUN_FLASH_SETTINGS,1,128},
        {"littlefs",876544u,131072u,FUN_FLASH_FILESYSTEM,1,128},
        {"scratch",1007616u,40960u,FUN_FLASH_SCRATCH,1,128},
    }},
    {1,2097152u,7,1384448u,{
        {"boot",0u,65536u,FUN_FLASH_BOOT,0,0},
        {"app_a",65536u,655360u,FUN_FLASH_IMAGE,0,0},
        {"app_b",720896u,655360u,FUN_FLASH_IMAGE,0,0},
        {"boot_metadata",1376256u,8192u,FUN_FLASH_METADATA,0,0},
        {"settings",1384448u,16384u,FUN_FLASH_SETTINGS,1,128},
        {"littlefs",1400832u,524288u,FUN_FLASH_FILESYSTEM,1,128},
        {"scratch",1925120u,172032u,FUN_FLASH_SCRATCH,1,128},
    }},
    {1,4194304u,7,3219456u,{
        {"boot",0u,65536u,FUN_FLASH_BOOT,0,0},
        {"app_a",65536u,1572864u,FUN_FLASH_IMAGE,0,0},
        {"app_b",1638400u,1572864u,FUN_FLASH_IMAGE,0,0},
        {"boot_metadata",3211264u,8192u,FUN_FLASH_METADATA,0,0},
        {"settings",3219456u,16384u,FUN_FLASH_SETTINGS,1,128},
        {"littlefs",3235840u,786432u,FUN_FLASH_FILESYSTEM,1,128},
        {"scratch",4022272u,172032u,FUN_FLASH_SCRATCH,1,128},
    }},
};
const fun_flash_layout *fun_flash_reference_layout(uint32_t capacity)
{
    for(unsigned i=0;i<sizeof(layouts)/sizeof(layouts[0]);++i)
        if(layouts[i].capacity==capacity)return &layouts[i];
    return 0;
}
