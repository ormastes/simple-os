#ifndef SIMPLEOS_RV64_CODEGEN_CALLS_INC_H
#define SIMPLEOS_RV64_CODEGEN_CALLS_INC_H

/* Functions that compiled programs call, shared by the two RV64 runtime files:
 * a kernel is linked with one of them. */
/* A word can carry the heap tag by chance, so the object and its elements must
 * lie in the kernel image, which holds the heap, before they are used. */
static RuntimeArray *simpleos_as_array(RuntimeValue v)
{
    const uintptr_t start = (uintptr_t)_start, end = (uintptr_t)_kernel_end;
    uintptr_t addr = (uintptr_t)DECODE_PTR(v);
    if (!IS_HEAP(v) || addr < start || addr > end - sizeof(RuntimeArray)) return 0;
    RuntimeArray *a = (RuntimeArray *)addr;
    if (a->hdr.type != HEAP_ARRAY || a->len > a->cap) return 0;
    uintptr_t items = (uintptr_t)runtime_array_items(a);
    if (items < start || items > end || items % _Alignof(RuntimeValue) ||
        a->cap > (end - items) / sizeof(RuntimeValue)) return 0;
    return a;
}

/* The same for a text. */
static const RuntimeString *simpleos_checked_string(RuntimeValue v)
{
    const RuntimeString *s = riscv_heap_string(v);
    return s && s->len <= (uintptr_t)_kernel_end - (uintptr_t)s->data ? s : 0;
}

RuntimeValue rt_raw_i64_to_string(RuntimeValue raw)
{
    /* RAW (untagged) int in, string out — the "raw" in the name is the whole
     * contract, so it must NOT go through simpleos_raw_or_encoded_int. */
    char buf[24];
    int64_t v = (int64_t)raw;
    int neg = v < 0;
    uint64_t mag = neg ? (uint64_t)(-(v + 1)) + 1U : (uint64_t)v;
    int i = (int)sizeof(buf);
    buf[--i] = 0;
    if (mag == 0) buf[--i] = '0';
    while (mag > 0 && i > 0) { buf[--i] = (char)('0' + (mag % 10U)); mag /= 10U; }
    if (neg && i > 0) buf[--i] = '-';
    return rt_string_from_cstr(&buf[i]);
}

void rt_panic(RuntimeValue msg_ptr, uint64_t msg_len)
{
    /* RAW ptr + len per the codegen table, matching runtime_native.c. */
    serial_puts("\r\n[PANIC] ");
    const char *p = (const char *)(uintptr_t)msg_ptr;
    if (p) {
        for (uint64_t i = 0; i < msg_len && i < 512U; i++) serial_putchar(p[i]);
    }
    serial_puts("\r\n");
    rt_qemu_exit_failure();
    for (;;) { __asm__ volatile("wfi"); }
}

/* Decimal parse with an optional sign, skipping leading/trailing ASCII space.
 * Non-numeric input yields 0, matching the hosted rt_string_to_int. */
RuntimeValue rt_string_to_int(RuntimeValue value)
{
    const RuntimeString *s = simpleos_checked_string(value);
    if (!s) return 0;

    uint32_t i = 0;
    while (i < s->len && (s->data[i] == ' ' || s->data[i] == '\t' ||
                          s->data[i] == '\n' || s->data[i] == '\r')) i++;
    int64_t sign = 1;
    if (i < s->len && (s->data[i] == '-' || s->data[i] == '+')) {
        if (s->data[i] == '-') sign = -1;
        i++;
    }
    int64_t acc = 0;
    int saw_digit = 0;
    while (i < s->len && s->data[i] >= '0' && s->data[i] <= '9') {
        acc = acc * 10 + (int64_t)(s->data[i] - '0');
        saw_digit = 1;
        i++;
    }
    if (!saw_digit) return 0;
    return (RuntimeValue)(sign * acc);
}

static int64_t simpleos_typed_word_at(int64_t arr, int64_t idx)
{
    RuntimeArray *a = simpleos_as_array(arr);
    if (!a) return 0;
    if (idx < 0) idx += (int64_t)a->len;
    if (idx < 0 || (uint64_t)idx >= a->len) return 0;
    /* A u64 of 2^60 or more is kept in a box (rt_value_u64_compact). */
    RuntimeValue item = runtime_array_items(a)[idx];
    return (int64_t)(IS_HEAP(item) ? rt_value_as_u64(item) : simpleos_raw_or_encoded_int(item));
}

int64_t rt_typed_words_u32_at(int64_t a, int64_t idx) { return simpleos_typed_word_at(a, idx) & 0xffffffffLL; }

int64_t rt_typed_words_u64_at(int64_t a, int64_t idx) { return simpleos_typed_word_at(a, idx); }

/* RV64 byte arrays store tagged integer slots, including sparse-sector data. */
int64_t rt_bytes_u8_at(RuntimeValue bytes, int64_t index)
{
    uintptr_t addr = (uintptr_t)DECODE_PTR(bytes);
    if (addr < (uintptr_t)__heap_start || addr > (uintptr_t)__heap_end - sizeof(RuntimeArray))
        return 0;
    RuntimeArray *array = (RuntimeArray *)addr;
    if (array->hdr.type != HEAP_ARRAY || array->len > array->cap) return 0;
    uintptr_t start = (uintptr_t)runtime_array_items(array);
    uintptr_t end = (uintptr_t)__heap_end;
    if (start < (uintptr_t)__heap_start || start >= end || start % _Alignof(RuntimeValue) ||
        array->len > (end - start) / sizeof(RuntimeValue)) return 0;
    if (index < 0) index += (int64_t)array->len;
    if (index < 0 || (uint64_t)index >= array->len) return 0;
    return simpleos_raw_or_encoded_int(runtime_array_items(array)[index]) & 0xff;
}

/* [value; count] of compiled code: a tagged element and a raw count. */
int64_t rt_array_repeat(int64_t value, int64_t count)
{
    if (count < 0) count = 0;
    if ((uint64_t)count > RV_HEAP_SIZE / sizeof(RuntimeValue)) rt_heap_exhausted((size_t)-1);
    RuntimeValue arr = rt_array_new(ENCODE_INT(count));
    for (int64_t i = 0; i < count; i++) rt_array_push(arr, value);
    return arr;
}

/* The hosted runtime prints this and exits; a kernel stops. */
__attribute__((noreturn)) void rt_array_range_fail(void)
{
    serial_puts("[PANIC] fill_span out of range\r\n");
    for (;;) __asm__ volatile("wfi");
}

/* Copies count elements. Returns count; a range that does not fit copies nothing
 * and gives -1 and a message. The two ranges may overlap. */
int64_t rt_array_write_span(int64_t dst, int64_t src, int64_t dst_off, int64_t src_off, int64_t count)
{
    if (count <= 0) return 0;
    RuntimeArray *d = simpleos_as_array(dst);
    RuntimeArray *s = simpleos_as_array(src);
    /* Compared with len - count, so that no offset or count can wrap. */
    if (!d || !s || dst_off < 0 || src_off < 0 || (uint64_t)count > d->len || (uint64_t)count > s->len ||
        (uint64_t)dst_off > d->len - (uint64_t)count || (uint64_t)src_off > s->len - (uint64_t)count) {
        serial_puts("[rt-array] write_span refused\r\n");
        return -1;
    }
    RuntimeValue *to = runtime_array_items(d) + dst_off;
    const volatile RuntimeValue *from = runtime_array_items(s) + src_off; /* volatile: this kernel has no memmove */
    if (to <= from) for (int64_t i = 0; i < count; i++) to[i] = from[i];
    else for (int64_t i = count; i-- > 0;) to[i] = from[i];
    return count;
}

int64_t rt_array_fill_span(int64_t dst, int64_t off, int64_t count, int64_t value)
{
    if (count <= 0) return 0;
    RuntimeArray *a = simpleos_as_array(dst);
    if (!a) return -1;
    if (off < 0 || (uint64_t)count > a->len || (uint64_t)off > a->len - (uint64_t)count) rt_array_range_fail();
    volatile RuntimeValue *slots = (volatile RuntimeValue *)runtime_array_items(a) + off;
    for (int64_t i = 0; i < count; i++) slots[i] = ENCODE_INT(value);
    __sync_synchronize();
    return count;
}

/* free() of this boot heap takes nothing back yet. */
void rt_free(void *ptr) { free(ptr); }

#include "rv64_llvm_text.inc.h"
#endif
