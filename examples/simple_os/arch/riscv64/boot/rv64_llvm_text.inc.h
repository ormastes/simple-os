#ifndef SIMPLEOS_RV64_LLVM_TEXT_INC_H
#define SIMPLEOS_RV64_LLVM_TEXT_INC_H

#include "../../common/boot/text_code_at.h"

/* Included by rv64_codegen_calls.inc.h. LLVM passes both tagged strings and
 * raw literals. A borrowed rt_interp_cstr pointer into either bump arena
 * retains its owner's counted length, including embedded NUL bytes. */
typedef struct {
    const char *data;
    size_t len;
} Rv64TextView;

static Rv64TextView rv64_text_view(RuntimeValue value)
{
    const Rv64TextView empty = {NULL, 0};
    uintptr_t addr = (uintptr_t)value;
    const uintptr_t end = (uintptr_t)_kernel_end;
    if (addr < (uintptr_t)_start || addr >= end) return empty;

    const RuntimeString *s = riscv_heap_string(value);
    /* Outside the heap the only text objects are constants (the letter table), and
     * their size is exact. Any other word there is a literal at an odd address
     * whose neighbour bytes happen to look like a header. */
    if (s && (uintptr_t)s < (uintptr_t)__heap_start && s->hdr.size != sizeof(*s) + s->len + 1)
        s = NULL;
    if (!s && addr >= (uintptr_t)__heap_start + sizeof(RuntimeString) &&
        addr < (uintptr_t)__heap_end && addr % _Alignof(RuntimeString) == 0) {
        const RuntimeString *owner = (const RuntimeString *)(addr - sizeof(RuntimeString));
        if (owner->hdr.type == HEAP_STRING && owner->hdr.size >= sizeof(*owner) + 1 &&
            owner->len == owner->hdr.size - sizeof(*owner) - 1)
            s = owner;
    }
    if (s) {
        if (s->len > end - (uintptr_t)s->data) return empty;
        return (Rv64TextView){s->data, s->len};
    }
    /* A literal can have any byte alignment, including the heap tag bit.
     * Do not reinterpret non-string heap handles as literal bytes. */
    if (IS_HEAP(value) && addr >= (uintptr_t)__heap_start) return empty;
    const char *raw = (const char *)addr;
    size_t len = 0;
    while (len < end - addr && raw[len]) ++len;
    if (len == end - addr) return empty;
    return (Rv64TextView){raw, len};
}

/* serial_println without SIMPLE_LLVM_CSTR_ABI (riscv_common.h). A word that is no
 * text, or an address outside the kernel image, is never read. */
static __attribute__((unused)) void rv64_serial_text(RuntimeValue value)
{
    Rv64TextView text = rv64_text_view(value);
    for (size_t i = 0; i < text.len; i++) uart_putc(text.data[i]);
}

int64_t rt_string_char_count(int64_t value)
{
    Rv64TextView text = rv64_text_view(value);
    int64_t count = 0;
    for (size_t i = 0; i < text.len; i++)
        count += ((text.data[i] & 0xc0) != 0x80);
    return count;
}

int64_t rt_strlen(const char *value)
{
    return (int64_t)rv64_text_view((RuntimeValue)(uintptr_t)value).len;
}

int64_t __simple_rt_string_byte_at(int64_t value, int64_t index)
{
    Rv64TextView text = rv64_text_view(value);
    if ((uint64_t)index >= text.len) return 0;
    return (unsigned char)text.data[index];
}

/* A length in bytes. rt_string_char_count is the len() of the language. */
RuntimeValue rt_string_len(RuntimeValue value)
{
    return (RuntimeValue)rv64_text_view(value).len;
}

RuntimeValue rt_string_data(RuntimeValue value)
{
    return (RuntimeValue)(uintptr_t)rv64_text_view(value).data;
}

/* Tagged slots, as every byte array of this runtime has: its readers untag, and
 * take a raw byte that divides by 8 (P is 80) for a tagged number. */
RuntimeValue rt_string_bytes(RuntimeValue value)
{
    Rv64TextView text = rv64_text_view(value);
    RuntimeValue arr = rt_array_new(ENCODE_INT((int64_t)text.len));
    for (size_t i = 0; i < text.len; i++)
        arr = rt_array_push_handle(arr, ENCODE_INT((int64_t)(uint8_t)text.data[i]));
    return arr;
}

RuntimeValue rt_string_char_code_at(RuntimeValue value, RuntimeValue index)
{
    Rv64TextView text = rv64_text_view(value);
    return simpleos_text_code_at(text.data, text.len, index);
}

int64_t __simple_rt_string_char_code_at(int64_t value, int64_t index)
{
    return rt_string_char_code_at(value, index);
}

int64_t rt_string_contains(int64_t value, int64_t needle)
{
    Rv64TextView text = rv64_text_view(value);
    Rv64TextView part = rv64_text_view(needle);
    if (!text.data || !part.data || part.len > text.len) return 0;
    if (!part.len) return 1;
    for (size_t i = 0; i <= text.len - part.len; ++i) {
        size_t j = 0;
        while (j < part.len && text.data[i + j] == part.data[j]) ++j;
        if (j == part.len) return 1;
    }
    return 0;
}

/* Match the hosted strtoll decimal prefix and saturation semantics without
 * signed overflow, including the extra unit of magnitude in INT64_MIN. */
int64_t rt_string_to_int_lenient(int64_t value)
{
    Rv64TextView text = rv64_text_view(value);
    size_t i = 0;
    while (i < text.len && (text.data[i] == ' ' ||
           (text.data[i] >= '\t' && text.data[i] <= '\r'))) ++i;
    int negative = i < text.len && text.data[i] == '-';
    if (negative || (i < text.len && text.data[i] == '+')) ++i;
    uint64_t limit = (uint64_t)INT64_MAX + negative;
    uint64_t magnitude = 0;
    while (i < text.len && text.data[i] >= '0' && text.data[i] <= '9') {
        unsigned digit = text.data[i++] - '0';
        if (magnitude > (limit - digit) / 10) return negative ? INT64_MIN : INT64_MAX;
        magnitude = magnitude * 10 + digit;
    }
    if (magnitude > INT64_MAX) return INT64_MIN;
    return negative ? -(int64_t)magnitude : (int64_t)magnitude;
}

/* RV64 arrays hold tagged slots. Allocate the result once: the boot bump
 * allocator cannot reclaim intermediate strings from repeated concatenation. */
static RuntimeValue rv64_join_text(const RuntimeValue *items, size_t count, Rv64TextView separator)
{
    size_t total = 0;
    if (count > 1 && !rv_size_mul(count - 1, separator.len, &total)) return NIL_VALUE;
    for (size_t i = 0; i < count; ++i) {
        if (!rv_size_add(total, rv64_text_view(items[i]).len, &total)) return NIL_VALUE;
    }
    if (total > UINT32_MAX - sizeof(RuntimeString) - 1) return NIL_VALUE;
    size_t bytes = sizeof(RuntimeString) + total + 1;
    RuntimeString *out = rv_alloc(bytes);
    if (!out) return NIL_VALUE;
    out->hdr.type = HEAP_STRING;
    out->hdr.size = (uint32_t)bytes;
    out->len = total;
    size_t pos = 0;
    for (size_t i = 0; i < count; ++i) {
        Rv64TextView item = rv64_text_view(items[i]);
        if (item.len > total - pos) return NIL_VALUE;
        for (size_t j = 0; j < item.len; ++j) out->data[pos++] = item.data[j];
        if (i + 1 < count) {
            if (separator.len > total - pos) return NIL_VALUE;
            for (size_t j = 0; j < separator.len; ++j) out->data[pos++] = separator.data[j];
        }
    }
    if (pos != total) return NIL_VALUE;
    out->data[pos] = 0;
    return ENCODE_PTR(out);
}

int64_t rt_strcat_tagged(int64_t left, int64_t right)
{
    const RuntimeValue pair[] = {left, right};
    return rv64_join_text(pair, 2, (Rv64TextView){"", 0});
}

int64_t rt_array_join_any(int64_t value, int64_t separator)
{
    uintptr_t address = (uintptr_t)DECODE_PTR(value);
    if (!IS_HEAP(value) || address < (uintptr_t)_start ||
        address > (uintptr_t)_kernel_end - sizeof(RuntimeArray))
        return rt_string_from_cstr("");
    RuntimeArray *array = simpleos_as_array(value);
    if (!array || !array->len) return rt_string_from_cstr("");
    if (array->len > array->cap) return NIL_VALUE;
    RuntimeValue *items = runtime_array_items(array);
    uintptr_t start = (uintptr_t)items;
    uintptr_t end = (uintptr_t)_kernel_end;
    if (start < (uintptr_t)_start || start >= end || start % _Alignof(RuntimeValue) ||
        array->len > (end - start) / sizeof(RuntimeValue)) return NIL_VALUE;
    return rv64_join_text(items, array->len, rv64_text_view(separator));
}
#endif
