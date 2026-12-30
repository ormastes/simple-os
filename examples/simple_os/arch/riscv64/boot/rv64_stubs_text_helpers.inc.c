RuntimeValue rt_text_to_bytes(RuntimeValue str)
{
    if (!IS_HEAP(str)) return rt_array_new(0);
    RuntimeString *s = (RuntimeString *)DECODE_PTR(str);
    if (!s || s->hdr.type != HEAP_STRING) return rt_array_new(0);
    RuntimeValue arr = rt_array_new((RuntimeValue)s->len);
    for (uint64_t i = 0; i < s->len; i++)
        rt_array_push(arr, ENCODE_INT((int64_t)(unsigned char)s->data[i]));
    return arr;
}

int8_t rt_typed_words_u64_set(RuntimeValue arr, int64_t idx, int64_t val)
{
    /* riscv64 rt_array_set takes a RAW index (see rt_index_set). */
    rt_array_set(arr, (RuntimeValue)idx, (RuntimeValue)rt_value_u64_compact(val));
    return 1;
}

/* Zero-filled [u8] of exactly `len` tagged slots (raw i64 argument; hosted
 * twin rt_byte_array_new_len). */
RuntimeValue rt_byte_array_new_len(RuntimeValue len)
{
    int64_t n = (int64_t)len;
    if (n < 0) rt_heap_exhausted((size_t)-1);
    /* Tagged: rt_array_new would read a raw length divisible by 8 as 1/8 of it. */
    RuntimeValue arr = rt_array_new(ENCODE_INT(n));
    if (arr == NIL_VALUE) return NIL_VALUE;
    for (int64_t i = 0; i < n; i++) {
        if (!rt_array_push(arr, ENCODE_INT(0))) return NIL_VALUE;
    }
    return arr;
}

/* Raw address of the element slots (non-FAM header: items pointer). */
RuntimeValue rt_array_data_ptr(RuntimeValue arr)
{
    if (!IS_HEAP(arr)) return 0;
    RuntimeArray *a = (RuntimeArray *)DECODE_PTR(arr);
    if (!a || a->hdr.type != HEAP_ARRAY) return 0;
    return (RuntimeValue)(uintptr_t)a->items;
}

/* No process cwd in the kernel: the root is the working directory. */
RuntimeValue rt_env_cwd(void)
{
    return rt_string_from_cstr("/");
}

/* FNV-1a 64 over the text bytes (hosted twin runtime_native.c rt_hash_text),
 * accepting a raw literal under the same guard as rt_native_eq so a heap
 * string and an equal literal hash identically. */
RuntimeValue rt_hash_text(RuntimeValue value)
{
    uint64_t hash = 14695981039346656037ULL;
    const RuntimeString *s = riscv_heap_string(value);
    if (s) {
        for (uint64_t i = 0; i < (uint64_t)s->len; i++) {
            hash ^= (uint8_t)s->data[i];
            hash *= 1099511628211ULL;
        }
        return (RuntimeValue)hash;
    }
    if (!riscv_plausible_raw_text(value)) return 0;
    for (const char *p = (const char *)(uintptr_t)value; *p; p++) {
        hash ^= (uint8_t)*p;
        hash *= 1099511628211ULL;
    }
    return (RuntimeValue)hash;
}

int8_t rt_heap_ref_wellformed(int64_t value)
{
    return (((uint64_t)value) & ~(uint64_t)TAG_MASK) >= 4096U ? 1 : 0;
}

RuntimeValue rt_volatile_read_u64(RuntimeValue addr)
{
    return (RuntimeValue)*(volatile uint64_t *)(uintptr_t)(uint64_t)addr;
}

RuntimeValue rt_volatile_write_u64(RuntimeValue addr, RuntimeValue value)
{
    *(volatile uint64_t *)(uintptr_t)(uint64_t)addr = (uint64_t)value;
    return NIL_VALUE;
}

/* Real (spinning) mutex provider for std.thread_sffi on freestanding riscv64.
 *
 * DBFS's device commit owner (device_commit_owner.spl) admits a lock provider
 * on SimpleOS only through a behavioural probe whose load-bearing leg is the
 * DOUBLE UNLOCK: releasing an already-released word must fail. A constant
 * "success" stub is rejected (fail closed), so this is a genuine lock word:
 * amoswap-acquire to take it, amoswap-release to drop it, and an unlock of a
 * word that was not held reports failure. Handles are 1-based slot indexes;
 * 0 means "no handle" and every op on it fails. */
#define RV_MUTEX_SLOTS 64U
static volatile uint32_t g_rv_mutex_words[RV_MUTEX_SLOTS + 1U];
static volatile uint32_t g_rv_mutex_next = 1U;

int64_t spl_mutex_create(void)
{
    uint32_t slot = __atomic_fetch_add(&g_rv_mutex_next, 1U, __ATOMIC_RELAXED);
    if (slot == 0U || slot > RV_MUTEX_SLOTS) return 0;
    g_rv_mutex_words[slot] = 0U;
    return (int64_t)slot;
}

int8_t spl_mutex_lock(int64_t handle)
{
    if (handle <= 0 || (uint64_t)handle > RV_MUTEX_SLOTS) return 0;
    while (__atomic_exchange_n(&g_rv_mutex_words[handle], 1U, __ATOMIC_ACQUIRE) != 0U) {
        __asm__ volatile("nop");
    }
    return 1;
}

int8_t spl_mutex_unlock(int64_t handle)
{
    if (handle <= 0 || (uint64_t)handle > RV_MUTEX_SLOTS) return 0;
    return __atomic_exchange_n(&g_rv_mutex_words[handle], 0U, __ATOMIC_RELEASE) == 1U ? 1 : 0;
}

RuntimeValue rt_string_char_at(RuntimeValue str, RuntimeValue idx)
{
    if (!IS_HEAP(str)) return NIL_VALUE;
    RuntimeString *s = (RuntimeString *)DECODE_PTR(str);
    int64_t i = (int64_t)idx;
    if (!s || s->hdr.type != HEAP_STRING || i < 0 || (uint64_t)i >= s->len) return NIL_VALUE;
    return rt_string_new((RuntimeValue)(uintptr_t)(s->data + i), 1);
}

RuntimeValue rt_string_chars(RuntimeValue str)
{
    RuntimeString *s = IS_HEAP(str) ? (RuntimeString *)DECODE_PTR(str) : (RuntimeString *)0;
    RuntimeValue arr = rt_array_new(ENCODE_INT(s && s->hdr.type == HEAP_STRING ? s->len : 0));
    if (!s || s->hdr.type != HEAP_STRING) return arr;
    for (uint32_t i = 0; i < s->len;) {
        uint8_t lead = (uint8_t)s->data[i];
        uint32_t width = 1;
        if (lead >= 0xC2 && lead <= 0xDF && i + 2 <= s->len) width = 2;
        else if (lead >= 0xE0 && lead <= 0xEF && i + 3 <= s->len) width = 3;
        else if (lead >= 0xF0 && lead <= 0xF4 && i + 4 <= s->len) width = 4;
        arr = rt_array_push_handle(arr, rt_string_new((RuntimeValue)(uintptr_t)&s->data[i], (RuntimeValue)width));
        i += width;
    }
    return arr;
}

RuntimeValue rt_string_eq(RuntimeValue a, RuntimeValue b)
{
    if (!IS_HEAP(a) || !IS_HEAP(b)) return 0;
    RuntimeString *sa = (RuntimeString *)DECODE_PTR(a);
    RuntimeString *sb = (RuntimeString *)DECODE_PTR(b);
    if (!sa || !sb || sa->hdr.type != HEAP_STRING || sb->hdr.type != HEAP_STRING) return 0;
    if (sa->len != sb->len) return 0;
    for (uint32_t i = 0; i < sa->len; i++) {
        if (sa->data[i] != sb->data[i]) return 0;
    }
    return 1;
}

#include "rv64_dict.inc.h"

RuntimeValue rt_string_starts_with(RuntimeValue str, RuntimeValue prefix)
{
    if (!IS_HEAP(str) || !IS_HEAP(prefix)) return 0;
    RuntimeString *s = (RuntimeString *)DECODE_PTR(str);
    RuntimeString *p = (RuntimeString *)DECODE_PTR(prefix);
    if (!s || !p || s->hdr.type != HEAP_STRING || p->hdr.type != HEAP_STRING) return 0;
    if (p->len > s->len) return 0;
    for (uint32_t i = 0; i < p->len; i++) {
        if (s->data[i] != p->data[i]) return 0;
    }
    return 1;
}

