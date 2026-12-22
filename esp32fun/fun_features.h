/* SPDX-License-Identifier: MIT */
#ifndef FUN_FEATURES_H
#define FUN_FEATURES_H
/* Disabled by default. The build frontend validates implementations and
 * dependencies before invoking a compiler; this header also checks C users. */
#ifndef FUN_USE_INTERRUPTS
#define FUN_USE_INTERRUPTS 0
#endif
#ifndef FUN_USE_TIME
#define FUN_USE_TIME 0
#endif
#ifndef FUN_USE_EVENTS
#define FUN_USE_EVENTS 0
#endif
#ifndef FUN_USE_SCHEDULER
#define FUN_USE_SCHEDULER 0
#endif
#ifndef FUN_USE_FLASH
#define FUN_USE_FLASH 0
#endif
#ifndef FUN_USE_SETTINGS
#define FUN_USE_SETTINGS 0
#endif
#ifndef FUN_USE_LITTLEFS
#define FUN_USE_LITTLEFS 0
#endif
#ifndef FUN_USE_BOOT_IMAGE
#define FUN_USE_BOOT_IMAGE 0
#endif
#ifndef FUN_USE_BOOT_METADATA
#define FUN_USE_BOOT_METADATA 0
#endif
#ifndef FUN_USE_BOOT_MANAGER
#define FUN_USE_BOOT_MANAGER 0
#endif
#ifndef FUN_USE_BOOT_UPDATE
#define FUN_USE_BOOT_UPDATE 0
#endif
#ifndef FUN_USE_BOOT_SELECTOR
#define FUN_USE_BOOT_SELECTOR 0
#endif
#ifndef FUN_USE_FREERTOS
#define FUN_USE_FREERTOS 0
#endif
#ifndef FUN_USE_WATCHDOG
#define FUN_USE_WATCHDOG 0
#endif
#ifndef FUN_USE_WATCHDOG_BOOT
#define FUN_USE_WATCHDOG_BOOT 0
#endif
#ifndef FUN_USE_MULTICORE
#define FUN_USE_MULTICORE 0
#endif
#if FUN_USE_SCHEDULER && FUN_USE_FREERTOS
#error "Select cooperative scheduling or FreeRTOS, not both"
#endif
#if FUN_USE_SCHEDULER && !FUN_USE_EVENTS
#error "The cooperative scheduler requires events"
#endif
#if FUN_USE_TIME && !FUN_USE_INTERRUPTS
#error "The target time service requires interrupts"
#endif
#if (FUN_USE_SETTINGS || FUN_USE_LITTLEFS) && !FUN_USE_FLASH
#error "Persistent services require flash access"
#endif
#if FUN_USE_BOOT_MANAGER && (!FUN_USE_BOOT_IMAGE || !FUN_USE_BOOT_METADATA)
#error "The boot manager requires signed images and redundant metadata"
#endif
#if FUN_USE_BOOT_UPDATE && !FUN_USE_BOOT_MANAGER
#error "The privileged update engine requires the boot manager"
#endif
#if FUN_USE_BOOT_SELECTOR && (!FUN_USE_BOOT_UPDATE || !FUN_USE_FLASH || !FUN_USE_WATCHDOG_BOOT)
#error "The selector requires updates, native flash and the early boot watchdog"
#endif
#if FUN_USE_WATCHDOG_BOOT && !FUN_USE_WATCHDOG
#error "Early boot supervision requires the native watchdog backend"
#endif
#if FUN_USE_FREERTOS && (!FUN_USE_INTERRUPTS || !FUN_USE_TIME || !FUN_USE_EVENTS)
#error "FreeRTOS requires interrupts, time and events"
#endif
#if FUN_USE_MULTICORE && (!FUN_USE_INTERRUPTS || !FUN_USE_EVENTS || !FUN_USE_WATCHDOG)
#error "Secondary-core workers require interrupts, events and watchdog supervision"
#endif
#endif
