/* SPDX-License-Identifier: MIT
 * Retained crash records: double-slot A/B storage, CRC-32 verification,
 * fault-safe write ordering and bounded post-reboot export. */
#include "fun_crash.h"
#include "fun_retained.h"

static void crash_barrier(void)
{
#if defined(__XTENSA__)
    __asm__ volatile("memw" ::: "memory");
#elif defined(__riscv)
    __asm__ volatile("fence rw,rw" ::: "memory");
#else
    __atomic_thread_fence(__ATOMIC_SEQ_CST);
#endif
}

static uintptr_t crash_irq_save(void)
{
#if defined(__XTENSA__)
    unsigned state;
    __asm__ volatile("rsil %0, 15\n memw" : "=a"(state) :: "memory");
    return (state & 15u) ^ 15u;
#elif defined(__riscv)
    uintptr_t state;
    __asm__ volatile("csrrci %0, mstatus, 8" : "=r"(state) :: "memory");
    return state & 8u;
#else
    return 0u;
#endif
}

static void crash_irq_restore(uintptr_t token)
{
#if defined(__XTENSA__)
    unsigned state, level;
    __asm__ volatile(
        "rsil %0, 15\n memw\n movi %1, 15\n xor %1, %1, %2\n"
        "extui %1, %1, 0, 4\n rsr %0, PS\n srli %0, %0, 4\n slli %0, %0, 4\n"
        "or %0, %0, %1\n wsr %0, PS\n rsync"
        : "=&a"(state), "=&a"(level) : "a"(token) : "memory");
#elif defined(__riscv)
    if (token & 8u) __asm__ volatile("csrsi mstatus, 8" ::: "memory");
#else
    (void)token;
#endif
}

static volatile uint32_t crash_writing;

static uint32_t crash_crc32_update(uint32_t crc, const void *data, size_t length)
{
    const uint8_t *p = (const uint8_t *)data;
    for (size_t i = 0; i < length; ++i) {
        crc ^= p[i];
        for (unsigned bit = 0; bit < 8u; ++bit)
            crc = (crc >> 1) ^ (UINT32_C(0xedb88320) & (0u - (crc & 1u)));
    }
    return crc;
}

static uint32_t crash_crc32_bytes(const void *data, size_t length)
{
    return ~crash_crc32_update(UINT32_MAX, data, length);
}

_Static_assert(offsetof(fun_crash_record, magic) == 0u, "magic must be the first field");

uint32_t fun_crash_record_crc32(const fun_crash_record *record)
{
    if (!record) return 0u;
    return crash_crc32_bytes(record, offsetof(fun_crash_record, crc32));
}

int fun_crash_record_valid(const fun_crash_record *record)
{
    if (!record) return 0;
    if (record->magic != FUN_CRASH_MAGIC || record->version != FUN_CRASH_VERSION || !record->sequence)
        return 0;
    if (record->kind == FUN_CRASH_NONE || record->kind > FUN_CRASH_OTHER)
        return 0;
    if (record->reset_class > FUN_RESET_DEEP_SLEEP)
        return 0;
    if (record->build_id[FUN_CRASH_BUILD_ID_MAX - 1u] != '\0')
        return 0;
    return record->crc32 == fun_crash_record_crc32(record);
}

static int crash_latest_index(const fun_crash_store *store)
{
    int v0 = fun_crash_record_valid(&store->slots[0]);
    int v1 = fun_crash_record_valid(&store->slots[1]);
    if (!v0 && !v1) return -1;
    if (v0 && !v1) return 0;
    if (!v0 && v1) return 1;
    return store->slots[1].sequence > store->slots[0].sequence ? 1 : 0;
}

static uint32_t crash_exported_crc(uint32_t seq, uint32_t record_crc)
{
    uint32_t words[2] = { seq, record_crc };
    return crash_crc32_bytes(words, sizeof(words)) ^ UINT32_C(0x5a3c96a5);
}

int fun_crash_store_clear(fun_crash_store *store)
{
    if (!store) return FUN_RUNTIME_INVALID;
    volatile uint8_t *p = (volatile uint8_t *)store;
    for (size_t i = 0; i < sizeof(*store); ++i) p[i] = 0u;
    crash_barrier();
    return fun_retained_writeback(store, sizeof(*store));
}

int fun_crash_record_write(fun_crash_store *store, const fun_crash_input *input)
{
    if (!store || !input) return FUN_RUNTIME_INVALID;
    if (input->kind == FUN_CRASH_NONE || (unsigned)input->kind > (unsigned)FUN_CRASH_OTHER)
        return FUN_RUNTIME_INVALID;
    if ((unsigned)input->reset_class > (unsigned)FUN_RESET_DEEP_SLEEP)
        return FUN_RUNTIME_INVALID;

    uintptr_t irq = crash_irq_save();
    if (crash_writing) {
        crash_irq_restore(irq);
        return FUN_RUNTIME_BUSY;
    }
    crash_writing = 1u;

    int best = crash_latest_index(store);
    uint32_t prev_seq = best >= 0 ? store->slots[best].sequence : 0u;
    if (prev_seq == UINT32_MAX) {
        crash_writing = 0u;
        crash_irq_restore(irq);
        return FUN_RUNTIME_OVERFLOW;
    }

    /* Always write to the inactive slot so the previous valid record survives
     * if this fault path is interrupted or hits a secondary exception. */
    unsigned target = best < 0 ? 0u : (1u - (unsigned)best);
    fun_crash_record *slot = &store->slots[target];
    volatile uint32_t *magic = &slot->magic;

    *magic = 0u;
    crash_barrier();

    slot->version = FUN_CRASH_VERSION;
    slot->sequence = prev_seq + 1u;
    slot->kind = (uint32_t)input->kind;
    slot->reset_class = (uint32_t)input->reset_class;
    slot->raw_reset_reason = input->raw_reset_reason;
    slot->pc = input->pc;
    slot->cause = input->cause;
    slot->fault_addr = input->fault_addr;
    slot->sp = input->sp;
    slot->code = input->code;
    for (unsigned i = 0; i < FUN_CRASH_CONTEXT_WORDS; ++i)
        slot->context[i] = input->context[i];
    for (unsigned i = 0; i < FUN_CRASH_BUILD_ID_MAX; ++i)
        slot->build_id[i] = '\0';
    if (input->build_id) {
        for (unsigned i = 0; i + 1u < FUN_CRASH_BUILD_ID_MAX && input->build_id[i]; ++i) {
            char ch = input->build_id[i];
            slot->build_id[i] = (ch >= 32 && ch <= 126) ? ch : '?';
        }
    }

    /* Compute CRC in place with virtual magic set, then seal magic last. */
    uint32_t sealed_magic = FUN_CRASH_MAGIC;
    uint32_t crc = crash_crc32_update(UINT32_MAX, &sealed_magic, sizeof(sealed_magic));
    crc = crash_crc32_update(crc, (const uint8_t *)slot + sizeof(sealed_magic),
                             offsetof(fun_crash_record, crc32) - sizeof(sealed_magic));
    slot->crc32 = ~crc;
    crash_barrier();
    *magic = FUN_CRASH_MAGIC;
    crash_barrier();
    /* The record must reach SRAM before the reset that usually follows. */
    int wb = fun_retained_writeback(store, sizeof(*store));
    crash_writing = 0u;
    crash_irq_restore(irq);
    return wb;
}

int fun_crash_read_latest(const fun_crash_store *store, fun_crash_record *out)
{
    if (!store || !out) return FUN_RUNTIME_INVALID;
    int best = crash_latest_index(store);
    if (best < 0) return FUN_RUNTIME_EMPTY;
    *out = store->slots[best];
    return FUN_RUNTIME_OK;
}

int fun_crash_has_pending(const fun_crash_store *store)
{
    if (!store) return 0;
    int best = crash_latest_index(store);
    if (best < 0) return 0;
    uint32_t seq = store->slots[best].sequence;
    uint32_t rec_crc = store->slots[best].crc32;
    if (store->exported_sequence == seq &&
        store->exported_crc32 == crash_exported_crc(seq, rec_crc))
        return 0;
    return 1;
}

int fun_crash_persist_pending(fun_crash_store *store, fun_crash_persist_fn writer, void *user)
{
    if (!store || !writer) return FUN_RUNTIME_INVALID;
    if (!fun_crash_has_pending(store)) return FUN_RUNTIME_EMPTY;
    fun_crash_record record;
    int r = fun_crash_read_latest(store, &record);
    if (r) return r;
    r = writer(user, &record);
    if (r) return r;
    store->exported_sequence = record.sequence;
    store->exported_crc32 = crash_exported_crc(record.sequence, record.crc32);
    crash_barrier();
    return fun_retained_writeback(store, sizeof(*store));
}

const char *fun_crash_kind_name(uint32_t kind)
{
    switch (kind) {
    case FUN_CRASH_NONE: return "none";
    case FUN_CRASH_PANIC: return "panic";
    case FUN_CRASH_ILLEGAL_INSTR: return "illegal-instr";
    case FUN_CRASH_ACCESS_FAULT: return "access-fault";
    case FUN_CRASH_STACK_GUARD: return "stack-guard";
    case FUN_CRASH_WATCHDOG: return "watchdog";
    case FUN_CRASH_BROWNOUT: return "brownout";
    case FUN_CRASH_SOFTWARE_RESET: return "software-reset";
    case FUN_CRASH_OTHER: return "other";
    default: return "unknown";
    }
}

const char *fun_crash_reset_name(uint32_t reset_class)
{
    switch (reset_class) {
    case FUN_RESET_POWER_ON: return "power-on";
    case FUN_RESET_SOFTWARE: return "software";
    case FUN_RESET_WATCHDOG: return "watchdog";
    case FUN_RESET_BROWNOUT: return "brownout";
    case FUN_RESET_DEEP_SLEEP: return "deep-sleep";
    default: return "unknown";
    }
}

typedef struct {
    char *buf;
    size_t cap, len;
    int overflow;
} crash_fmt;

static void fmt_char(crash_fmt *f, char c)
{
    if (f->len + 1u < f->cap) f->buf[f->len++] = c;
    else f->overflow = 1;
}

static void fmt_str(crash_fmt *f, const char *s)
{
    if (!s) s = "";
    while (*s) fmt_char(f, *s++);
}

static void fmt_u32(crash_fmt *f, uint32_t v)
{
    char tmp[10];
    unsigned n = 0;
    do { tmp[n++] = (char)('0' + (v % 10u)); v /= 10u; } while (v);
    while (n--) fmt_char(f, tmp[n]);
}

static void fmt_hex32(crash_fmt *f, uint32_t v)
{
    static const char hex[] = "0123456789abcdef";
    fmt_str(f, "0x");
    for (unsigned i = 0; i < 8u; ++i)
        fmt_char(f, hex[(v >> (28u - 4u * i)) & 15u]);
}

int fun_crash_format(const fun_crash_record *record, char *out, size_t capacity)
{
    if (!record || !out || !capacity) return FUN_RUNTIME_INVALID;
    out[0] = '\0';
    if (!fun_crash_record_valid(record)) return FUN_RUNTIME_STATE;
    crash_fmt f = { out, capacity, 0u, 0 };
    fmt_str(&f, "CRASH seq="); fmt_u32(&f, record->sequence);
    fmt_str(&f, " kind="); fmt_str(&f, fun_crash_kind_name(record->kind));
    fmt_str(&f, " reset="); fmt_str(&f, fun_crash_reset_name(record->reset_class));
    fmt_str(&f, " raw="); fmt_hex32(&f, record->raw_reset_reason);
    fmt_str(&f, " pc="); fmt_hex32(&f, record->pc);
    fmt_str(&f, " cause="); fmt_hex32(&f, record->cause);
    fmt_str(&f, " addr="); fmt_hex32(&f, record->fault_addr);
    fmt_str(&f, " sp="); fmt_hex32(&f, record->sp);
    fmt_str(&f, " code="); fmt_hex32(&f, record->code);
    fmt_str(&f, " build="); fmt_str(&f, record->build_id[0] ? record->build_id : "none");
    out[f.len] = '\0';
    if (f.overflow) return FUN_RUNTIME_FULL;
    return (int)f.len;
}
