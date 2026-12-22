/* SPDX-FileCopyrightText: 2020-2024 Espressif Systems (Shanghai) CO LTD */
/* SPDX-FileCopyrightText: 2015-2023 Espressif Systems (Shanghai) CO LTD */
/* SPDX-FileCopyrightText: 2015-2024 Espressif Systems (Shanghai) CO LTD */
/* SPDX-License-Identifier: Apache-2.0 */
/* GPIO interrupt field operations adapted from pinned gpio_ll.h. Ownership,
 * bounded dispatch and restoration are ESP32fun code. Numeric register facts
 * and upstream notices are in targets/runtime_gpio_esp32c3.h and
 * targets/runtime_gpio_esp32s3.h. */
#ifndef FUN_GPIO_INTERRUPTS_H
#define FUN_GPIO_INTERRUPTS_H
#include "fun_interrupts.h"
#if defined(ESP32FUN_ESP32C3)
#include "targets/runtime_gpio_esp32c3.h"
#elif defined(ESP32FUN_ESP32S3)
#include "targets/runtime_gpio_esp32s3.h"
#elif defined(ESP32FUN_ESP32C2)
#include "targets/runtime_gpio_esp32c2.h"
#elif defined(ESP32FUN_ESP32C6)
#include "targets/runtime_gpio_esp32c6.h"
#elif defined(ESP32FUN_ESP32H2)
#include "targets/runtime_gpio_esp32h2.h"
#elif defined(ESP32FUN_ESP32C5)
#include "targets/runtime_gpio_esp32c5.h"
#elif defined(ESP32FUN_ESP32P4)
#include "targets/runtime_gpio_esp32p4.h"
#elif defined(ESP32FUN_ESP32)
#include "targets/runtime_gpio_esp32.h"
#elif defined(ESP32FUN_ESP32S2)
#include "targets/runtime_gpio_esp32s2.h"
#else
#error "This target's GPIO interrupt backend is pending implementation"
#endif
#ifndef FUN_GPIO_IRQ_MASK_TYPE
#define FUN_GPIO_IRQ_MASK_TYPE uint32_t
#endif
#ifndef FUN_GPIO_IRQ_VALID_MASK
#define FUN_GPIO_IRQ_VALID_MASK ((UINT64_C(1)<<FUN_GPIO_IRQ_PINS)-1u)
#endif
typedef FUN_GPIO_IRQ_MASK_TYPE fun_gpio_irq_mask;
static inline int fun_gpio_irq_pin_valid(unsigned pin)
{ return pin<FUN_GPIO_IRQ_PINS && (FUN_GPIO_IRQ_VALID_MASK&(UINT64_C(1)<<pin)); }
#ifndef FUN_GPIO_IRQ_READ
#define FUN_GPIO_IRQ_READ(a) (*(volatile uint32_t *)(uintptr_t)(a))
#define FUN_GPIO_IRQ_WRITE(a,v) (*(volatile uint32_t *)(uintptr_t)(a)=(uint32_t)(v))
#endif
typedef void (*fun_gpio_irq_handler)(void *context,unsigned pin);
enum { FUN_GPIO_IRQ_RISING=1, FUN_GPIO_IRQ_FALLING=2, FUN_GPIO_IRQ_CHANGE=3,
       FUN_GPIO_IRQ_LOW=4, FUN_GPIO_IRQ_HIGH=5 };
typedef struct {
    unsigned active,line;
    fun_gpio_irq_mask owned;
    struct { uint32_t saved;fun_gpio_irq_handler callback;void *context; } pin[FUN_GPIO_IRQ_PINS];
} fun_gpio_interrupts;
static inline void fun_gpio_irq_clear(fun_gpio_irq_mask bits)
{
    FUN_GPIO_IRQ_WRITE(FUN_GPIO_IRQ_CLEAR,(uint32_t)bits);
#ifdef FUN_GPIO_IRQ_CLEAR_HIGH
    FUN_GPIO_IRQ_WRITE(FUN_GPIO_IRQ_CLEAR_HIGH,(uint32_t)(bits>>32));
#endif
}
static inline void fun_gpio_irq_dispatch(void *context)
{
    fun_gpio_interrupts *gpio=context;
    fun_gpio_irq_mask pending=FUN_GPIO_IRQ_READ(FUN_GPIO_IRQ_STATUS);
#ifdef FUN_GPIO_IRQ_STATUS_HIGH
    pending|=(fun_gpio_irq_mask)FUN_GPIO_IRQ_READ(FUN_GPIO_IRQ_STATUS_HIGH)<<32;
#endif
    pending&=gpio->owned;fun_gpio_irq_clear(pending);
    for(unsigned pin=0;pin<FUN_GPIO_IRQ_PINS;++pin)
        if(pending&((fun_gpio_irq_mask)1u<<pin))gpio->pin[pin].callback(gpio->pin[pin].context,pin);
}
/* Zero-initialize caller-owned storage and keep it alive until deinit. Init
 * requires globally masked main context after fun_irq_init(). Owns the shared
 * GPIO source; refuses any existing pin interrupt, including NMI enables.
 * Configure pad input/direction first. Pin-mode calls on owned pins would clear
 * their IRQ fields and are forbidden until remove/deinit. */
static inline int fun_gpio_irq_init(fun_gpio_interrupts *gpio,unsigned line,unsigned priority,unsigned flags)
{
    if(!gpio || (flags&~FUN_IRQ_ALLOW_NESTING))return FUN_RUNTIME_INVALID;
    fun_critical_token token=fun_irq_save();int result=FUN_RUNTIME_BUSY;
    if(token || gpio->active || fun_irq_in_handler())goto done;
    for(unsigned pin=0;pin<FUN_GPIO_IRQ_PINS;++pin)
        if(fun_gpio_irq_pin_valid(pin) && (FUN_GPIO_IRQ_READ(FUN_GPIO_IRQ_PIN_BASE+4u*pin)&FUN_GPIO_IRQ_ENABLE_MASK))goto done;
    result=fun_irq_bind(FUN_IRQ_GPIO_SOURCE,line,priority,fun_gpio_irq_dispatch,gpio,flags);
    if(!result){*gpio=(fun_gpio_interrupts){0};gpio->line=line;gpio->active=1;}
done:
    fun_irq_restore(token);return result;
}
/* Main context. One callback/owner per pin. ISR callbacks must acknowledge
 * any level condition and must not block, allocate or format output. A level
 * remaining asserted is bounded/disabled by the common IRQ dispatcher. */
static inline int fun_gpio_irq_add(fun_gpio_interrupts *gpio,unsigned pin,unsigned type,
                                    fun_gpio_irq_handler callback,void *context)
{
    if(!gpio || !fun_gpio_irq_pin_valid(pin) || type<1 || type>5 || !callback)return FUN_RUNTIME_INVALID;
    if(fun_irq_in_handler())return FUN_RUNTIME_BUSY;
    fun_critical_token token=fun_irq_save();int result=FUN_RUNTIME_STATE;
    if(gpio->active){
        fun_gpio_irq_mask bit=(fun_gpio_irq_mask)1u<<pin;uintptr_t address=FUN_GPIO_IRQ_PIN_BASE+4u*pin;
        uint32_t old=FUN_GPIO_IRQ_READ(address);
        if((gpio->owned&bit) || (old&FUN_GPIO_IRQ_ENABLE_MASK))result=FUN_RUNTIME_BUSY;
        else{
            gpio->pin[pin].saved=old&FUN_GPIO_IRQ_FIELDS;
            gpio->pin[pin].callback=callback;gpio->pin[pin].context=context;gpio->owned|=bit;
            fun_gpio_irq_clear(bit);
            FUN_GPIO_IRQ_WRITE(address,(old&~FUN_GPIO_IRQ_FIELDS)|FUN_GPIO_IRQ_NORMAL_ENABLE|(type<<FUN_GPIO_IRQ_TYPE_SHIFT));
            result=0;
        }
    }
    fun_irq_restore(token);return result;
}
static inline int fun_gpio_irq_remove(fun_gpio_interrupts *gpio,unsigned pin)
{
    if(!gpio || !fun_gpio_irq_pin_valid(pin))return FUN_RUNTIME_INVALID;
    if(fun_irq_in_handler())return FUN_RUNTIME_BUSY;
    fun_critical_token token=fun_irq_save();int result=FUN_RUNTIME_STATE;
    if(gpio->active && (gpio->owned&((fun_gpio_irq_mask)1u<<pin))){
        uintptr_t address=FUN_GPIO_IRQ_PIN_BASE+4u*pin;
        FUN_GPIO_IRQ_WRITE(address,(FUN_GPIO_IRQ_READ(address)&~FUN_GPIO_IRQ_FIELDS)|gpio->pin[pin].saved);
        fun_gpio_irq_clear((fun_gpio_irq_mask)1u<<pin);gpio->owned&=~((fun_gpio_irq_mask)1u<<pin);result=0;
    }
    fun_irq_restore(token);return result;
}
static inline int fun_gpio_irq_deinit(fun_gpio_interrupts *gpio)
{
    if(!gpio)return FUN_RUNTIME_INVALID;
    if(fun_irq_in_handler())return FUN_RUNTIME_BUSY;
    fun_critical_token token=fun_irq_save();int result=FUN_RUNTIME_STATE;
    if(gpio->active){
        for(unsigned pin=0;pin<FUN_GPIO_IRQ_PINS;++pin)
            if(gpio->owned&((fun_gpio_irq_mask)1u<<pin))(void)fun_gpio_irq_remove(gpio,pin);
        result=fun_irq_unbind(gpio->line);gpio->active=0;
    }
    fun_irq_restore(token);return result;
}
#endif
