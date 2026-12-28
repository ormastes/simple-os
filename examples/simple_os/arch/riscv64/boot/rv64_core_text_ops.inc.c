RuntimeValue rt_string_to_upper(RuntimeValue str)
{
    if (!IS_HEAP(str)) return str;
    RuntimeString *s = (RuntimeString *)DECODE_PTR(str);
    if (!s || s->hdr.type != HEAP_STRING) return str;
    RuntimeString *out = (RuntimeString *)rv_alloc(sizeof(RuntimeString) + s->len + 1U);
    if (!out) return str;
    out->hdr.type = HEAP_STRING;
    out->hdr.size = (uint32_t)(sizeof(RuntimeString) + s->len + 1U);
    out->len = s->len;
    for (uint32_t i = 0; i < s->len; i++) {
        char c = s->data[i];
        out->data[i] = (c >= 'a' && c <= 'z') ? (char)(c - ('a' - 'A')) : c;
    }
    out->data[s->len] = 0;
    return ENCODE_PTR(out);
}

RuntimeValue rt_string_to_lower(RuntimeValue str)
{
    if (!IS_HEAP(str)) return str;
    RuntimeString *s = (RuntimeString *)DECODE_PTR(str);
    if (!s || s->hdr.type != HEAP_STRING) return str;
    RuntimeString *out = (RuntimeString *)rv_alloc(sizeof(RuntimeString) + s->len + 1U);
    if (!out) return str;
    out->hdr.type = HEAP_STRING;
    out->hdr.size = (uint32_t)(sizeof(RuntimeString) + s->len + 1U);
    out->len = s->len;
    for (uint32_t i = 0; i < s->len; i++) {
        char c = s->data[i];
        out->data[i] = (c >= 'A' && c <= 'Z') ? (char)(c + ('a' - 'A')) : c;
    }
    out->data[s->len] = 0;
    return ENCODE_PTR(out);
}

static int rt_is_ascii_whitespace(char c)
{
    return c == ' ' || c == '\t' || c == '\n' || c == '\r';
}

RuntimeValue rt_string_trim(RuntimeValue str)
{
    if (!IS_HEAP(str)) return str;
    RuntimeString *s = (RuntimeString *)DECODE_PTR(str);
    if (!s || s->hdr.type != HEAP_STRING || s->len == 0) return str;

    uint32_t start = 0;
    while (start < s->len && rt_is_ascii_whitespace(s->data[start])) start++;

    uint32_t end = s->len;
    while (end > start && rt_is_ascii_whitespace(s->data[end - 1])) end--;

    uint32_t out_len = end - start;
    RuntimeString *out = (RuntimeString *)rv_alloc(sizeof(RuntimeString) + out_len + 1U);
    if (!out) return str;
    out->hdr.type = HEAP_STRING;
    out->hdr.size = (uint32_t)(sizeof(RuntimeString) + out_len + 1U);
    out->len = out_len;
    for (uint32_t i = 0; i < out_len; i++) out->data[i] = s->data[start + i];
    out->data[out_len] = 0;
    return ENCODE_PTR(out);
}

RuntimeValue str_byte_at_impl(RuntimeValue str, RuntimeValue idx) __asm__("str.byte_at");
RuntimeValue str_byte_at_impl(RuntimeValue str, RuntimeValue idx)
{
    if (!IS_HEAP(str)) return 0;
    RuntimeString *s = (RuntimeString *)DECODE_PTR(str);
    int64_t i = (int64_t)idx;
    if (!s || s->hdr.type != HEAP_STRING || i < 0 || (uint32_t)i >= s->len) return 0;
    return (RuntimeValue)(uint8_t)s->data[i];
}

static uint64_t harden_mix64(uint64_t value)
{
    value ^= value >> 30;
    value *= 0xbf58476d1ce4e5b9ULL;
    value ^= value >> 27;
    value *= 0x94d049bb133111ebULL;
    value ^= value >> 31;
    return value;
}

RuntimeValue rt_riscv_harden_canary_value(void)
{
    uint64_t cycle = 0;
    uint64_t time = 0;
    uint64_t instret = 0;
    __asm__ volatile("rdcycle %0" : "=r"(cycle));
    __asm__ volatile("rdtime %0" : "=r"(time));
    __asm__ volatile("rdinstret %0" : "=r"(instret));
    uint64_t mixed = harden_mix64(
        cycle ^ (time << 17) ^ (instret << 33) ^ (uintptr_t)&rt_riscv_harden_canary_value
    );
    mixed &= 0x7fffffffffffffffULL;
    return (RuntimeValue)(mixed == 0 ? 1 : mixed);
}

/* ---------------------------------------------------------------------------
 * Runtime surface needed by REAL product modules, not just hello world.
 *
 * Added 2026-08-31 while bringing the toolchain components (caret, the linter,
 * the MCP dispatcher, the test-runner parser) up in-guest on riscv64. The
 * hello-world lane only ever needed serial output, so this baremetal runtime
 * stopped at ~113 rt_* entry points; the moment a real product module is linked
 * in, ld.lld reports the rest as undefined and the freestanding link dies.
 *
 * These are PORTS of the existing hosted ABI in src/runtime/runtime_native.c
 * into the baremetal runtime — exactly what the rest of this file already is —
 * NOT new rt_* symbols. Every name here is already declared in
 * src/runtime/runtime.h and already implemented for hosted targets; the
 * semantics are copied from there and the encoding is adapted to this file's
 * tagging (raw int64 in/out for lengths, indices and booleans, RuntimeValue for
 * strings and arrays), which is the convention rt_array_len and
 * rt_string_starts_with above already follow.
 *
 * Bounded on purpose: allocation goes through rv_alloc, which draws on the
 * 64 KiB freestanding bump heap, so the array helpers inherit the same growth
 * ceiling rt_array_push_handle enforces.
 * ------------------------------------------------------------------------ */

RuntimeValue rt_string_ends_with(RuntimeValue str, RuntimeValue suffix)
{
    if (!IS_HEAP(str) || !IS_HEAP(suffix)) return 0;
    RuntimeString *s = (RuntimeString *)DECODE_PTR(str);
    RuntimeString *p = (RuntimeString *)DECODE_PTR(suffix);
    if (!s || !p || s->hdr.type != HEAP_STRING || p->hdr.type != HEAP_STRING) return 0;
    if (p->len > s->len) return 0;
    uint32_t off = s->len - p->len;
    for (uint32_t i = 0; i < p->len; i++) {
        if (s->data[off + i] != p->data[i]) return 0;
    }
    return 1;
}

/* strcmp semantics, sign-normalised to -1/0/1. There is no libc here, so the
 * comparison walks the bytes directly. */
RuntimeValue rt_text_cmp_any(RuntimeValue left, RuntimeValue right)
{
    RuntimeString *a = IS_HEAP(left) ? (RuntimeString *)DECODE_PTR(left) : (RuntimeString *)0;
    RuntimeString *b = IS_HEAP(right) ? (RuntimeString *)DECODE_PTR(right) : (RuntimeString *)0;
    if (a && a->hdr.type != HEAP_STRING) a = 0;
    if (b && b->hdr.type != HEAP_STRING) b = 0;
    uint32_t la = a ? a->len : 0;
    uint32_t lb = b ? b->len : 0;
    uint32_t n = la < lb ? la : lb;
    for (uint32_t i = 0; i < n; i++) {
        uint8_t ca = (uint8_t)a->data[i];
        uint8_t cb = (uint8_t)b->data[i];
        if (ca != cb) return (RuntimeValue)(int64_t)(ca < cb ? -1 : 1);
    }
    if (la == lb) return 0;
    return (RuntimeValue)(int64_t)(la < lb ? -1 : 1);
}

