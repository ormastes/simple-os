RuntimeValue rt_string_to_upper(RuntimeValue str)
{
    if (!IS_HEAP(str)) return str;
    RuntimeString *s = (RuntimeString *)DECODE_PTR(str);
    if (!s || s->hdr.type != HEAP_STRING) return text_shared(str);
    RuntimeString *out = (RuntimeString *)rv_alloc(sizeof(RuntimeString) + s->len + 1U);
    if (!out) return text_shared(str);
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
    if (!s || s->hdr.type != HEAP_STRING) return text_shared(str);
    RuntimeString *out = (RuntimeString *)rv_alloc(sizeof(RuntimeString) + s->len + 1U);
    if (!out) return text_shared(str);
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
    if (!s || s->hdr.type != HEAP_STRING || s->len == 0) return text_shared(str);

    uint32_t start = 0;
    while (start < s->len && rt_is_ascii_whitespace(s->data[start])) start++;

    uint32_t end = s->len;
    while (end > start && rt_is_ascii_whitespace(s->data[end - 1])) end--;

    uint32_t out_len = end - start;
    RuntimeString *out = (RuntimeString *)rv_alloc(sizeof(RuntimeString) + out_len + 1U);
    if (!out) return text_shared(str);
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
    if (!s || s->hdr.type != HEAP_STRING || i < 0 || (uint64_t)i >= s->len) return 0;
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

