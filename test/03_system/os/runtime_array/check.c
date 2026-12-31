/* One entry point per check, so that a runtime that lacks a function or gets
 * one thing wrong fails that check only. Exit 0 pass, 77 stopped by the
 * runtime, any other value the number of the failed step. */
typedef long long i64;
typedef unsigned long long u64;
extern i64 rt_array_new_with_cap(i64 cap);
extern i64 rt_array_push(i64 array, i64 value);
extern i64 rt_array_fill_span(i64 array, i64 off, i64 count, i64 value);
extern signed char rt_array_set_len_known(i64 array, i64 len);
extern i64 rt_bytes_alloc_packed(i64 len);
extern i64 rt_any_cast_int(i64 value);
extern i64 rt_string_from_cstr(const char *text);
#define MAX_I64 0x7fffffffffffffffLL
#define INT(v) ((i64)((u64)(v) << 3))
#define WANT(cond) do { step++; if (!(cond)) return step; } while (0)

#ifdef OWN_HEAP /* what a riscv64 kernel gets from its linker script */
__asm__(".bss\n.balign 16\n.globl __heap_start, __heap_end\n__heap_start: .zero 0x3000000\n__heap_end:\n.text");
void rv64_stack_guard_check(void) {}
#endif

static void leave(i64 code)
{
#if defined(__x86_64__)
    __asm__ volatile("syscall" : : "a"(60LL), "D"(code));
#elif defined(__aarch64__)
    register i64 x0 __asm__("x0") = code; register i64 x8 __asm__("x8") = 93;
    __asm__ volatile("svc 0" : : "r"(x0), "r"(x8));
#elif defined(__arm__)
    register int r0 __asm__("r0") = (int)code; register int r7 __asm__("r7") = 1;
    __asm__ volatile("svc 0" : : "r"(r0), "r"(r7));
#else
    register i64 a0 __asm__("a0") = code; register i64 a7 __asm__("a7") = 93;
    __asm__ volatile("ecall" : : "r"(a0), "r"(a7));
#endif
    for (;;) {}
}

static volatile i64 *slots(i64 array)
{
    char *p = (char *)(u64)(array & ~7LL);
#ifdef INLINE_SLOTS
    return (volatile i64 *)(p + 16);
#elif defined(ITEMS_PTR32)
    return (volatile i64 *)(u64)*(volatile unsigned *)(p + 16);
#else
    return *(volatile i64 **)(p + 24);
#endif
}

static int same(i64 array, i64 a, i64 b, i64 c, i64 d, i64 e)
{
    volatile i64 *s = slots(array);
    return s[0] == INT(a) && s[1] == INT(b) && s[2] == INT(c) && s[3] == INT(d) && s[4] == INT(e);
}

#ifdef BUILT_ARRAY
/* For a runtime whose heap is at a physical address, and for the arm32 source, whose
 * layout the arm64 runtime does not have. */
static __attribute__((aligned(8))) unsigned char memory[128];
static i64 new_array(void)
{
    memory[0] = 2;
#if defined(INLINE_SLOTS) || defined(ITEMS_PTR32)
    *(unsigned *)(memory + 8) = 5; *(unsigned *)(memory + 12) = 8;
#ifdef ITEMS_PTR32
    *(unsigned *)(memory + 16) = (unsigned)(u64)(memory + 32); /* linked below 4 GiB */
#endif
#else
    *(u64 *)(memory + 8) = 5; *(u64 *)(memory + 16) = 8; *(void **)(memory + 24) = memory + 32;
#endif
    for (int i = 0; i < 5; i++) slots((i64)memory)[i] = INT(i + 1);
    return (i64)memory | 1;
}
#else
static i64 new_array(void)
{
    i64 a = rt_array_new_with_cap(INT(8));
    for (int i = 1; i <= 5; i++) rt_array_push(a, INT(i));
    return a;
}
#endif

/* The runtime calls one of these to stop. This file is linked first, so they
 * take the place of the runtime's own. Nothing may have been written. */
static i64 ranged;
static void stopped(void) { leave(ranged && same(ranged, 1, 2, 3, 4, 5) ? 77 : 99); }
void rt_array_range_fail(void) { stopped(); }
void rt_heap_exhausted(__SIZE_TYPE__ bytes) { leave(88); }
#ifdef SPL_SHIM
void rt_panic(i64 message) { stopped(); }
void rt_print_char(i64 value) { stopped(); }
#endif

/* a.extend(b) passes count -1: all of b. x86_64 has its own check below. */
#if defined(BYTE_READS) || defined(JOIN_TEXTS_ONLY) || (defined(__aarch64__) && defined(HEAP_AT))
extern signed char rt_array_extend_i64(i64 to, i64 from, i64 count);
extern i64 rt_array_len(i64 array);
static int extends_all(void)
{
    i64 a = new_array();
    if (!rt_array_set_len_known(a, 4) || !rt_array_extend_i64(a, a, -1) || rt_array_len(a) != 8) return 0;
    for (int i = 0; i < 8; i++) if (slots(a)[i] != INT(i % 4 + 1)) return 0;
#if defined(INLINE_SLOTS) && defined(BUILT_ARRAY)
    /* The count is a plain number: 8 is not a boxed 1. */
    static __attribute__((aligned(8))) unsigned char room[160] = { 2 };
    i64 b = (i64)room | 1;
    *(unsigned *)(room + 12) = 16;
    if (!rt_array_extend_i64(b, a, 8) || rt_array_len(b) != 8 || slots(b)[7] != INT(4)) return 0;
#endif
    return !rt_array_extend_i64(a, 3, -1);
}
#else
static int extends_all(void) { return 1; }
#endif

static int count(void)
{
    int step = 0;
    i64 a = new_array();
    WANT(extends_all());
    a = new_array();
    WANT(same(a, 1, 2, 3, 4, 5));
    WANT(rt_array_fill_span(a, 1, 3, 0) == 3);
    WANT(rt_array_fill_span(a, 0, 5, 0) == 5);
    WANT(rt_array_fill_span(a, 4, 1, 0) == 1);
    WANT(rt_array_fill_span(a, 0, 0, 9) == 0);
    WANT(rt_array_fill_span(a, 0, -2, 9) == 0);
    WANT(rt_array_fill_span(3, 0, 1, 9) == -1);
    return 0;
}

static int value(void)
{
    int step = 0;
    i64 a = new_array();
    rt_array_fill_span(a, 1, 3, 200);
    WANT(same(a, 1, 200, 200, 200, 5));
    rt_array_fill_span(a, 2, 1, -7);
    WANT(same(a, 1, 200, -7, 200, 5));
    rt_array_fill_span(a, 0, 5, 0);
    WANT(same(a, 0, 0, 0, 0, 0));
    return 0;
}

static int length(void)
{
    int step = 0;
    i64 a = new_array();
    WANT(rt_array_set_len_known(a, 2) == 1);
    WANT(rt_array_set_len_known(a, -1) == 0);
    WANT(rt_array_set_len_known(a, 1000) == 0);
    WANT(rt_array_set_len_known(a, 1LL << 32) == 0);
    WANT(rt_array_set_len_known(a, MAX_I64) == 0);
    WANT(rt_array_set_len_known(3, 0) == 0);
    WANT(rt_array_fill_span(a, 0, 2, 9) == 2);
    ranged = 0;
    rt_array_fill_span(a, 1, 2, 9);
    return 100;
}

static int packed(void)
{
    int step = 0;
    i64 p = rt_bytes_alloc_packed(INT(6));
    volatile unsigned char *b = (volatile unsigned char *)slots(p);
    WANT(rt_array_fill_span(p, 0, 6, 0x1ff) == 6 && b[0] == 255 && b[5] == 255);
    WANT(rt_array_fill_span(p, 1, 4, 0) == 4 && b[0] == 255 && !b[1] && !b[4] && b[5] == 255);
    WANT(rt_array_set_len_known(p, 3) == 1 && rt_array_set_len_known(p, 1 << 20) == 0);
    return 0;
}

/* Reads and writes at an index that the array does not have: 0 or nil, and nothing changes. The
 * helpers rt_arm_array_get_*, which the language does not use for an index, refuse a negative one. */
#ifdef BYTE_READS
extern i64 rt_bytes_u8_at(i64 array, i64 index), rt_array_get_byte_raw(i64 array, i64 index);
extern i64 rt_arm_array_get_byte_u32(i64 array, i64 index), rt_arm_array_get_u16_le(i64 array, i64 index);
extern i64 rt_arm_array_get_u32_le(i64 array, i64 index), rt_array_get(i64 array, i64 index);
extern i64 rt_array_set(i64 array, i64 index, i64 value), rt_array_remove(i64 array, i64 index);
extern i64 rt_index_get(i64 array, i64 index), rt_index_set(i64 array, i64 index, i64 value);
extern i64 rt_tuple_get(i64 array, i64 index), rt_tuple_set(i64 array, i64 index, i64 value);
extern double rt_typed_f64_at(i64 array, i64 index);
extern signed char rt_typed_f64_set(i64 array, i64 index, double value);
static int bytes(void)
{
    int step = 0;
    i64 a = new_array(), after = new_array(), far = 1LL << 32;
    WANT(rt_bytes_u8_at(a, 0) == 1 && rt_bytes_u8_at(a, 4) == 5 && rt_bytes_u8_at(a - 1, 4) == 5);
    WANT(rt_arm_array_get_u16_le(a, 3) == 0x504 && rt_arm_array_get_u32_le(a, 1) == 0x5040302);
    i64 seen = 0;
    for (i64 i = 5; i < 30; i++) seen |= rt_bytes_u8_at(a, i) | rt_bytes_u8_at(a - 1, i) | rt_array_get_byte_raw(a, INT(i));
    WANT(seen == 0);
    WANT(rt_arm_array_get_u16_le(a, 4) == 5 && rt_arm_array_get_u32_le(a, 3) == 0x504);
    WANT(rt_arm_array_get_u16_le(a, -1) == 0 && rt_arm_array_get_u32_le(a, -1) == 0 && rt_arm_array_get_u32_le(a, -3) == 0);
    WANT(rt_bytes_u8_at(a, -1) == 5 && !rt_bytes_u8_at(a, -6) && !rt_arm_array_get_byte_u32(a, far) && !rt_arm_array_get_byte_u32(a, -1));
    i64 text = rt_string_from_cstr("a text of some length, longer than its header");
    for (i64 i = 0; i < 4; i++) seen |= rt_bytes_u8_at(text, i) | rt_bytes_u8_at(text - 1, i) | rt_bytes_u8_at(INT(5), i) | rt_bytes_u8_at(3, i) | rt_bytes_u8_at(0, i);
    WANT(seen == 0);
    WANT(rt_array_get(a, far) == 3 && rt_index_get(a, INT(far)) == 3 && rt_tuple_get(a, far) == 3);
    WANT(rt_array_set(a, far, INT(9)) == 3 && rt_index_set(a, INT(far), INT(9)) == 3 && rt_tuple_set(a, far, INT(9)) == 0);
    WANT(rt_array_remove(a, far) == 3 && rt_typed_f64_at(a, far) == 0.0 && rt_typed_f64_set(a, far, 9.0) == 0);
    WANT(same(a, 1, 2, 3, 4, 5) && same(after, 1, 2, 3, 4, 5));
    return 0;
}
void check_bytes(void) { leave(bytes()); }
#endif

/* Reads of a text just past its end and at an index of more than 32 bits. */
#ifdef TEXT_READS
#if defined(__riscv)
/* The heap of these runtimes is at a physical address. */
static __attribute__((aligned(8))) struct { unsigned type, size; u64 len; char data[8]; } word = { 1, 24, 5, "hello" };
extern i64 byte_at(i64 text, i64 index) __asm__("str.byte_at");
#else
#if defined(__x86_64__)
#define NO_CODE 0
#else
#define NO_CODE -1
#endif
extern i64 rt_string_substr(i64 text, i64 start), rt_string_char_code_at(i64 text, i64 index);
extern i64 __simple_rt_string_char_code_at(i64 text, i64 index), rt_find(i64 receiver, i64 value);
#endif
extern i64 rt_string_char_at(i64 text, i64 index);
#if defined(__x86_64__)
extern i64 string_byte_at(i64 text, i64 index), string_char_at(i64 text, i64 index);
extern i64 string_char_code(i64 text, i64 index), rt_text_find(i64 text, i64 part, i64 start);
#elif defined(__aarch64__)
extern i64 rt_array_set_len_known_text(i64 array, i64 len);
#endif
static int text(void)
{
    int step = 0;
    const i64 outside[] = { 5, 1LL << 32, (1LL << 32) + 1 };
#if defined(__riscv)
    i64 t = (i64)&word | 1;
    WANT(byte_at(t, 4) == 'o');
#else
    i64 t = rt_string_from_cstr("hello");
    WANT(rt_string_char_code_at(t, 4) == 'o');
    /* Self-hosted code counts characters: 1, 2, 3 and 4 bytes, and one more. */
    static const i64 codes[] = { 'h', 0xe9, 0x20ac, 0x1f600, 'P', 0 };
    i64 words = rt_string_from_cstr("h\xc3\xa9\xe2\x82\xac\xf0\x9f\x98\x80P");
    for (int i = 0; i < 6; i++) WANT(__simple_rt_string_char_code_at(words, i) == codes[i]);
    WANT(__simple_rt_string_char_code_at(words, -1) == 0);
    /* `.find` on a receiver of unknown type: the position in a text and in an array. */
    i64 list = rt_array_new_with_cap(2);
    rt_array_push(list, INT(3));
    rt_array_push(list, INT(4));
    WANT(rt_find(t, rt_string_from_cstr("lo")) == 3 && rt_find(t, rt_string_from_cstr("x")) == -1);
    WANT(rt_find(list, INT(4)) == 1 && rt_find(list, INT(5)) == -1);
#endif
    for (int i = 0; i < 3; i++) {
        i64 at = outside[i];
#if defined(__riscv)
        WANT(byte_at(t, at) == 0);
#ifndef BYTE_AT_ONLY
        WANT(rt_string_char_at(t, at) == 3);
#endif
#else
        WANT(rt_string_char_at(t, at) == 3 && rt_string_char_code_at(t, at) == NO_CODE);
        WANT(*(u64 *)((rt_string_substr(t, INT(at)) & ~7LL) + 8) == 0);
#endif
#if defined(__x86_64__)
        WANT(string_byte_at(t, at) == 0 && string_char_at(t, at) == 3 && string_char_code(t, at) == 0);
        WANT(rt_text_find(t, rt_string_from_cstr("e"), at) == -1);
#elif defined(__aarch64__)
        WANT(rt_array_set_len_known_text(new_array(), 1LL << 32) != rt_array_set_len_known_text(new_array(), 2));
#endif
    }
    return 0;
}
void check_text(void) { leave(text()); }
#endif

/* A width past the end of the pixels copies the rest of the row, in every row. */
#ifdef __x86_64__
extern i64 rt_alloc(i64 bytes), rt_free(i64 block);
/* Only a live block is given back, and only once: two owners would write to it. */
static int free_steps(void)
{
    static const i64 literal[2] __attribute__((aligned(16)));
    int step = 0;
    i64 a = rt_alloc(40), b = rt_alloc(40), c;
    WANT(a && b && a != b);
    *(volatile i64 *)a = 7;
    rt_free(0); rt_free(3); rt_free((i64)literal); rt_free(a + 1); rt_free(a + 16);
    c = rt_alloc(40);
    WANT(c != a && *(volatile i64 *)a == 7);
    rt_free(a);
    WANT(rt_alloc(40) == a && *(volatile i64 *)a == 0);
    rt_free(a); rt_free(a);
    WANT(rt_alloc(40) == a);
    WANT(rt_alloc(40) != a);
    return 0;
}
void check_free(void) { leave(free_steps()); }

extern signed char rt_array_extend_i64(i64 to, i64 from, i64 count);
extern i64 rt_array_get(i64 array, i64 index);
extern i64 rt_array_len(i64 array);
extern i64 rt_dict_new(i64 capacity);
extern i64 rt_dict_set(i64 dict, i64 key, i64 value);
extern i64 rt_dict_get(i64 dict, i64 key);
extern i64 rt_dict_copy(i64 dict);
static int extend(void)
{
    int step = 0;
    i64 to = new_array(), from = new_array(), bytes = rt_bytes_alloc_packed(0), more = rt_bytes_alloc_packed(300);
    WANT(rt_array_extend_i64(to, from, 2) && rt_array_len(to) == 7);
    WANT(same(to, 1, 2, 3, 4, 5) && slots(to)[5] == INT(1) && slots(to)[6] == INT(2));
    WANT(!rt_array_extend_i64(to, from, 6) && rt_array_len(to) == 7);
    WANT(rt_array_extend_i64(to, from, 0) && !rt_array_extend_i64(to, 0, 1) && rt_array_len(to) == 7);
    WANT(rt_array_extend_i64(to, to, 7) && rt_array_len(to) == 14 && slots(to)[13] == INT(2));
    rt_array_fill_span(more, 0, 300, 200);
    WANT(rt_array_extend_i64(bytes, more, 300) && rt_array_extend_i64(bytes, from, 5));
    WANT(rt_array_len(bytes) == 305 && rt_array_get(bytes, 299) == 200 && rt_array_get(bytes, 304) == 5);
    WANT(rt_array_extend_i64(from, more, 300) && rt_array_len(from) == 305 && slots(from)[304] == INT(200));
    /* A negative count means all of them: what compiled a.extend(b) passes. */
    i64 all = rt_bytes_alloc_packed(0);
    WANT(rt_array_extend_i64(all, more, -1) && rt_array_len(all) == 300 && rt_array_get(all, 299) == 200);
    WANT(rt_array_extend_i64(all, all, -1) && rt_array_len(all) == 600 && !rt_array_extend_i64(all, 0, -1));
    /* Many bytes behind few get their room at once, not in doublings that stay behind. */
    more = rt_bytes_alloc_packed(5001);
    i64 few = rt_bytes_alloc_packed(0), next;
    WANT(rt_array_extend_i64(few, more, -1) && rt_array_len(few) == 5001);
    next = rt_bytes_alloc_packed(0);
    WANT(next - few > 5000 && next - few < 6000);
    i64 dict = rt_dict_new(8), copy;
    for (i64 i = 1; i <= 40; i++) rt_dict_set(dict, INT(i), INT(i * 2));
    copy = rt_dict_copy(dict);
    WANT(copy != dict && rt_dict_get(copy, INT(40)) == INT(80));
    rt_dict_set(copy, INT(1), INT(9));
    WANT(rt_dict_get(dict, INT(1)) == INT(2) && rt_dict_get(copy, INT(1)) == INT(9));
    WANT(rt_dict_copy(3) == 3 && rt_dict_copy(from) == from);
    return 0;
}
void check_extend(void) { leave(extend()); }

/* `[]` takes a header and no slots, and every use of it works without them. */
extern i64 rt_array_new(i64 capacity), rt_array_copy(i64 array), rt_array_concat(i64 a, i64 b);
extern i64 rt_array_slice(i64 array, i64 start, i64 end), rt_array_clear(i64 array), rt_pop(i64 array);
extern i64 rt_native_eq(i64 a, i64 b);
extern signed char rt_array_set(i64 array, i64 index, i64 value);
extern i64 rt_index_get(i64 array, i64 index);
extern void rt_array_free(i64 array);
static unsigned size_of(i64 array) { return *(volatile unsigned *)((array & ~7LL) + 4); }
static int empty(void)
{
    int step = 0;
    i64 a = rt_array_new(16), next = new_array(); /* 16: what compiled code passes for `[]` */
    WANT(size_of(a) == 32 && size_of(rt_array_new(3)) == 32 + 3 * 8);
    WANT(rt_array_len(a) == 0 && rt_array_get(a, 0) == 3 && rt_array_get(a, -1) == 3 && rt_index_get(a, 0) == 3);
    rt_array_set(a, 0, INT(9));
    WANT(rt_pop(a) == 3 && rt_array_fill_span(a, 0, 0, 9) == 0 && rt_array_set_len_known(a, 1) == 0);
    rt_array_clear(a);
    WANT(rt_native_eq(a, rt_array_new(16)) && !rt_native_eq(a, next));
    WANT(rt_array_len(rt_array_copy(a)) == 0 && rt_array_len(rt_array_concat(a, a)) == 0);
    WANT(rt_array_len(rt_array_concat(a, next)) == 5 && rt_array_len(rt_array_slice(a, 0, 4)) == 0);
    WANT(rt_array_len(a) == 0 && same(next, 1, 2, 3, 4, 5));
    i64 two = rt_array_slice(next, 1, 3), three = rt_array_concat(two, rt_array_slice(next, 0, 1));
    WANT(rt_array_len(two) == 2 && rt_array_get(two, 0) == INT(2) && rt_array_get(two, 1) == INT(3));
    WANT(rt_array_len(three) == 3 && rt_array_get(three, 2) == INT(1) && same(next, 1, 2, 3, 4, 5));
    i64 other = rt_array_new(16), copy = rt_array_copy(a);
    for (i64 i = 0; i < 1000; i++) {
        rt_array_push(a, INT(i)); rt_array_push(other, INT(-i));
        if (i < 9) rt_array_push(copy, INT(i + 5));
        WANT(rt_array_len(a) == i + 1);
    }
    for (i64 i = 0; i < 1000; i++) if (rt_array_get(a, i) != INT(i) || rt_array_get(other, i) != INT(-i)) return 90;
    WANT(rt_array_len(copy) == 9 && rt_array_get(copy, 8) == INT(13) && same(next, 1, 2, 3, 4, 5));
    rt_array_free(rt_array_new(16)); rt_array_free(other); rt_array_free(rt_array_new(16));
    WANT(rt_array_get(a, 999) == INT(999) && same(next, 1, 2, 3, 4, 5));
    return 0;
}
void check_empty(void) { leave(empty()); }

extern void rt_fb_blit_array32(i64 to, i64 to_stride, i64 pixels, i64 stride, i64 width, i64 height);
static int blit(void)
{
    int step = 0;
    static unsigned screen[24];
    rt_fb_blit_array32((i64)screen, 8, new_array(), 1, -1, 2);
    WANT(screen[0] == INT(1) && screen[4] == INT(5) && screen[5] == 0);
    WANT(screen[8] == INT(2) && screen[11] == INT(5) && screen[12] == 0);
    return 0;
}
void check_blit(void) { leave(blit()); }
#endif

/* Negative indexes: the table is in negative_index.c. NEGATIVE is the number of functions of it
 * that the runtime has, so that a missing one is noticed. */
#ifdef NEGATIVE
extern int negative_index_table(i64 array, volatile i64 *items, i64 text);
static int wrong;
static void say(const char *text)
{
    i64 n = 0;
    while (text[n]) n++;
#if defined(__x86_64__)
    i64 done;
    __asm__ volatile("syscall" : "=a"(done) : "a"(1LL), "D"(1LL), "S"(text), "d"(n) : "rcx", "r11", "memory");
#elif defined(__aarch64__)
    register i64 x0 __asm__("x0") = 1; register const char *x1 __asm__("x1") = text;
    register i64 x2 __asm__("x2") = n; register i64 x8 __asm__("x8") = 64;
    __asm__ volatile("svc 0" : "+r"(x0) : "r"(x1), "r"(x2), "r"(x8) : "memory");
#else
    register i64 a0 __asm__("a0") = 1; register const char *a1 __asm__("a1") = text;
    register i64 a2 __asm__("a2") = n; register i64 a7 __asm__("a7") = 64;
    __asm__ volatile("ecall" : "+r"(a0) : "r"(a1), "r"(a2), "r"(a7) : "memory");
#endif
}
/* One line for a function, with its first wrong index as a digit where it has one. */
void negative_index_wrong(const char *what, i64 index)
{
    static const char *last;
    char digit[2] = { index < 0 && index > -10 ? (char)('0' - index) : '?', 0 };
    wrong++;
    if (last == what) return;
    last = what;
    say("      wrong: "); say(what); say(index < 0 ? " at -" : " at "); say(digit); say("\n");
}
#if defined(__riscv)
/* The riscv64 runtimes take their heap, a third each, from the linker script and read bytes only
 * there. Array and text are at its end, which nothing here fills. */
#ifndef OWN_HEAP
__asm__(".bss\n.balign 16\n.globl __heap_start\n__heap_start: .space 98304\n.globl __heap_end\n__heap_end:\n.text\n");
void rv64_stack_guard_check(void) { } /* in boot_entry.c, which is not linked here */
#endif
extern unsigned char __heap_end[];
#define PLACE (__heap_end - 512)
#else
static __attribute__((aligned(16))) unsigned char place[512];
#define PLACE place
#endif
#ifdef HEAP_AT
/* This runtime has its heap at a fixed address. */
static void map_heap(void)
{
#if defined(__aarch64__)
    register i64 x0 __asm__("x0") = HEAP_AT; register i64 x1 __asm__("x1") = 65536; register i64 x2 __asm__("x2") = 3;
    register i64 x3 __asm__("x3") = 0x32; register i64 x4 __asm__("x4") = -1; register i64 x5 __asm__("x5") = 0;
    register i64 x8 __asm__("x8") = 222;
    __asm__ volatile("svc 0" : "+r"(x0) : "r"(x1), "r"(x2), "r"(x3), "r"(x4), "r"(x5), "r"(x8) : "memory");
#else
    register i64 a0 __asm__("a0") = HEAP_AT; register i64 a1 __asm__("a1") = 65536; register i64 a2 __asm__("a2") = 3;
    register i64 a3 __asm__("a3") = 0x32; register i64 a4 __asm__("a4") = -1; register i64 a5 __asm__("a5") = 0;
    register i64 a7 __asm__("a7") = 222;
    __asm__ volatile("ecall" : "+r"(a0) : "r"(a1), "r"(a2), "r"(a3), "r"(a4), "r"(a5), "r"(a7) : "memory");
#endif
}
#endif
static i64 placed_text(void)
{
    unsigned char *p = PLACE + 256;
    *(unsigned *)p = 1; *(unsigned *)(p + 4) = 24; *(u64 *)(p + 8) = 5;
#ifndef TEXT_DATA
#define TEXT_DATA 16
#endif
    for (int i = 0; i < 6; i++) p[TEXT_DATA + i] = "abcde"[i];
    return (i64)p | 1;
}
static i64 placed_array(void)
{
#ifdef BUILT_ARRAY
    i64 from = new_array();
    for (int i = 0; i < 128; i++) PLACE[i] = memory[i];
    i64 a = (i64)PLACE | 1;
#ifdef ITEMS_PTR32
    *(unsigned *)(PLACE + 16) = (unsigned)(u64)(PLACE + 32);
#elif !defined(INLINE_SLOTS)
    *(void **)(PLACE + 24) = PLACE + 32;
#endif
    (void)from;
    return a;
#else
    return new_array();
#endif
}
static int negative(void)
{
#ifdef HEAP_AT
    map_heap();
#endif
    i64 a = placed_array();
#if defined(NO_TEXT)
    i64 t = 0; /* s[i] needs a second file there */
#elif defined(BUILT_ARRAY)
    i64 t = placed_text();
#else
    i64 t = rt_string_from_cstr("abcde");
#endif
    int rows = negative_index_table(a, slots(a), t);
#ifdef PACKED
    extern i64 rt_array_new_with_cap_u64(i64 cap), rt_bytes_u8_at(i64 array, i64 index);
    extern signed char rt_typed_words_u64_push(i64 array, i64 value), rt_array_set(i64 array, i64 index, i64 value);
    extern signed char rt_bytes_u8_set(i64 array, i64 index, i64 value);
    i64 words = rt_array_new_with_cap_u64(8);
    for (int i = 1; i <= 5; i++) rt_typed_words_u64_push(words, i);
    if (negative_index_table(words, slots(words), t) != rows) return 90;
    i64 p = rt_bytes_alloc_packed(INT(3));
    volatile unsigned char *b = (volatile unsigned char *)slots(p);
    b[0] = 1; b[1] = 2; b[2] = 3;
    if (rt_bytes_u8_at(p, -1) != 3 || rt_bytes_u8_at(p, -3) != 1 || rt_bytes_u8_at(p, -4) != 0) negative_index_wrong("packed bytes, read", -1);
    rt_bytes_u8_set(p, -1, 7); rt_array_set(p, -2, INT(8)); rt_bytes_u8_set(p, -4, 9); rt_array_set(p, -4, INT(9));
    if (b[0] != 1 || b[1] != 8 || b[2] != 7) negative_index_wrong("packed bytes, write", -1);
#endif
    if (rows != NEGATIVE) return 100 + rows;
    return wrong ? 1 : 0;
}
void check_negative(void) { leave(negative()); }
#endif

/* The contract of rt_any_cast_int in runtime_native.c of ormastes/simple. */
static int cast(void)
{
    static const struct { const char *text; i64 want; } text[] = {
        {"5", 53}, {"-", 45}, {" ", 32}, {"\xc3\xa9", 0xe9}, {"\xe2\x82\xac", 0x20ac}, {"\xf0\x9f\x98\x80", 0x1f600},
        {"", 0}, {"42", 42}, {"-17", -17}, {"+8", 8}, {" \t\v\f\r\n12", 12}, {"12ab", 12}, {"ab", 0}, {"\xc3\xa9\xc3\xa9", 0},
        {"9223372036854775807", MAX_I64}, {"99999999999999999999", MAX_I64}, {"-99999999999999999999", -MAX_I64 - 1},
    };
    int step = 0;
    for (unsigned i = 0; i < sizeof text / sizeof *text; i++)
        WANT(rt_any_cast_int(rt_string_from_cstr(text[i].text)) == text[i].want);
    static const struct { double number; i64 want; } number[] = {
        {3.75, 3}, {-3.75, -3}, {0.5, 0}, {-0.0, 0}, {1e15, 1000000000000000},
    };
    for (unsigned i = 0; i < sizeof number / sizeof *number; i++) {
        union { double number; u64 bits; } f = { number[i].number };
        WANT(rt_any_cast_int((i64)((f.bits & ~7ULL) | 2)) == number[i].want);
    }
    WANT(rt_any_cast_int(INT(77)) == 77 && rt_any_cast_int(INT(-77)) == -77 && rt_any_cast_int(0) == 0);
    WANT(rt_any_cast_int(11) == 1 && rt_any_cast_int(19) == 0 && rt_any_cast_int(3) == 3);
    i64 array = new_array();
    WANT(rt_any_cast_int(array) == array);
    return 0;
}

void check_count(void) { leave(count()); }
void check_value(void) { leave(value()); }
void check_packed(void) { leave(packed()); }
void check_cast(void) { leave(cast()); }
extern i64 rt_string_to_byte_array(i64 text) __attribute__((weak));
void check_to_bytes(void)
{
    if (!rt_string_to_byte_array) leave(1);
    i64 array = rt_string_to_byte_array(rt_string_from_cstr("a\xc3\xa9"));
    leave(slots(array)[0] == INT('a') && slots(array)[1] == INT(0xc3) && slots(array)[2] == INT(0xa9) ? 0 : 2);
}
/* The last step must stop: length shrank to 2, so [1, 3) is outside. */
void check_length(void) { leave(length()); }
static void range(i64 off, i64 n) { ranged = new_array(); rt_array_fill_span(ranged, off, n, 9); leave(1); }
void check_range1(void) { range(3, 3); }
void check_range2(void) { range(-1, 2); }
void check_range3(void) { range(MAX_I64, 2); }
void check_range4(void) { range(2, MAX_I64); }

#if defined(JOINS) || defined(JOIN_ARRAY) || defined(LETTERS)
#ifdef JOIN_ARRAY /* arm64: rt_string_join has a one-block body of its own */
#define JOIN rt_array_join
#else
#define JOIN rt_string_join
#endif
#ifdef __arm__
typedef unsigned text_len;
#else
typedef u64 text_len;
#endif
extern i64 JOIN(i64 array, i64 separator);
#ifdef OWN_HEAP /* that runtime has no rt_string_from_cstr */
extern i64 rt_string_new(i64 bytes, i64 len);
i64 rt_string_from_cstr(const char *text) { i64 n = 0; while (text[n]) n++; return rt_string_new((i64)text, n); }
#endif
static const unsigned char *text_at(i64 text) { return (const unsigned char *)(__SIZE_TYPE__)(text & ~7LL) + 8; }
/* 1 when `text` is a text of exactly these bytes. */
static int is_text(i64 text, const char *want, text_len len)
{
    if ((text & 7) != 1 || *(const text_len *)text_at(text) != len) return 0;
    const unsigned char *data = text_at(text) + sizeof(text_len);
    for (text_len i = 0; i < len; i++) if (data[i] != (unsigned char)want[i]) return 0;
    return data[len] == 0;
}
#endif

#ifdef LETTERS
extern i64 rt_string_new(i64 bytes, i64 len);
extern i64 rt_string_char_at(i64 text, i64 index);
extern i64 rt_string_len(i64 text) __attribute__((weak));
extern i64 rt_string_concat(i64 a, i64 b) __attribute__((weak));
extern i64 rt_text_to_lower_ascii(i64 text) __attribute__((weak));
extern i64 rt_text_to_upper_ascii(i64 text) __attribute__((weak));
extern signed char rt_string_eq(i64 a, i64 b) __attribute__((weak));
extern i64 rt_free(i64 block) __attribute__((weak));
extern void free(void *block);
static i64 letter(int byte) { char c = (char)byte; return rt_string_new((i64)(__SIZE_TYPE__)&c, 1); }
static i64 text_of(const char *text) { i64 n = 0; while (text[n]) n++; return rt_string_new((i64)(__SIZE_TYPE__)text, n); }
/* All texts of one byte are the same 256 objects: scanners that cut one letter after
 * the other left 213 MB behind in the first picture of the desktop. */
static int letters(void)
{
    int step = 0;
    i64 seen[256];
    for (int i = 0; i < 256; i++) {
        char want = (char)i;
        seen[i] = letter(i);
        WANT(is_text(seen[i], &want, 1));
        step--;
    }
    step++;
    for (int i = 0; i < 256; i++) {
        WANT(letter(i) == seen[i] && (i == 0 || seen[i] != seen[i - 1]));
        step--;
    }
    step++;
    /* 10,000 letters take no memory. The heaps hand out rising addresses. */
    i64 word = text_of("aXc"), before = text_of("aa");
    for (int i = 0; i < 10000; i++) if (rt_string_char_at(word, 1) != seen['X']) return 90;
    i64 after = text_of("bb");
    WANT(after - before > 0 && after - before < 256);
    /* Nobody can give one back, and the blocks made next are others. */
    for (int i = 0; i < 256; i++) {
        void *block = (void *)(__SIZE_TYPE__)(seen[i] & ~7LL);
#ifndef __x86_64__ /* its C free is for the caller of malloc; Simple code has rt_free */
        free(block);
#endif
        if (rt_free) { rt_free((i64)(__SIZE_TYPE__)block); rt_free(seen[i]); }
    }
    i64 one = text_of("cc"), two = text_of("dd");
    WANT(one != two && is_text(one, "cc", 2) && is_text(two, "dd", 2));
    for (int i = 0; i < 256; i++) {
        char want = (char)i;
        WANT(letter(i) == seen[i] && is_text(seen[i], &want, 1) && one != seen[i] && two != seen[i]);
        step--;
    }
    step++;
    /* A text made to be filled later is its own. */
    i64 empty = rt_string_new(0, 1), other = rt_string_new(0, 1);
    WANT(empty != other && empty != seen[0] && is_text(empty, "", 1));
    /* The other functions know a letter as a text and leave it as it is. */
#ifndef __arm__ /* there both give the text back unchanged */
    if (rt_text_to_lower_ascii) WANT(is_text(rt_text_to_lower_ascii(seen['A']), "a", 1));
    if (rt_text_to_upper_ascii) WANT(is_text(rt_text_to_upper_ascii(seen['a']), "A", 1));
#endif
    WANT(is_text(seen['A'], "A", 1) && is_text(seen['a'], "a", 1));
    if (rt_string_len) WANT(rt_string_len(seen['A']) == rt_string_len(empty));
    if (rt_string_eq) WANT(rt_string_eq(seen['A'], letter('A')) && !rt_string_eq(seen['A'], seen['B']));
    if (rt_string_concat) WANT(is_text(rt_string_concat(seen['A'], seen[0xe9]), "A\xe9", 2));
    return 0;
}
void check_letters(void) { leave(letters()); }

#ifdef RELEASE
extern i64 rt_string_free(i64 text), rt_string_unscoped(i64 text), rt_string_release_fresh(i64 text, i64 unscoped);
extern i64 rt_string_new_literal(i64 bytes, i64 len), rt_value_to_string(i64 value), rt_string_trim(i64 text);
extern i64 rt_string_split(i64 text, i64 separator) __attribute__((weak));
extern i64 rt_string_repeat(i64 text, i64 count), rt_string_replace(i64 text, i64 old, i64 with), rt_string_to_lower(i64 text);
extern i64 rt_strcat_tagged(i64 a, i64 b), rt_string_concat(i64 a, i64 b), rt_array_join_any(i64 array, i64 separator);
/* What a release gives back is handed out again, so it may only be a text that nobody
 * else holds. 1 = given back, 0 = refused and unchanged. */
static int release(void)
{
    static const struct { unsigned type, size; u64 len; char data[8]; } outside __attribute__((aligned(16))) = { 1, 21, 4, "none" };
    int step = 0;
    i64 kept = text_of("kept"), gone = text_of("gone");
    WANT(rt_string_unscoped(gone) == 1 && rt_string_unscoped(3) == 0);
    WANT(rt_string_release_fresh(gone, 0) == 0 && is_text(gone, "gone", 4));
    WANT(rt_string_free(gone + 16) == 0 && rt_string_free(gone - 1) == 0 && is_text(gone, "gone", 4));
    WANT(rt_string_release_fresh(gone, 1) == 1 && rt_string_free(gone) == 0);
    WANT(text_of("next") == gone && is_text(gone, "next", 4) && is_text(kept, "kept", 4));
    WANT(rt_string_free(0) == 0 && rt_string_free(3) == 0 && rt_string_free(letter('A')) == 0);
    WANT(rt_string_free((i64)(__SIZE_TYPE__)&outside | 1) == 0 && rt_string_free(new_array()) == 0);
    /* Texts with a second holder. */
    i64 literal = rt_string_new_literal((i64)(__SIZE_TYPE__)"literal", 7);
    WANT(rt_string_free(literal) == 0 && is_text(literal, "literal", 7));
    i64 same = text_of("same");
    WANT(rt_string_free(rt_value_to_string(same)) == 0 && is_text(same, "same", 4));
    i64 empty = text_of(""), trimmed = rt_string_trim(empty);
    WANT(trimmed != empty || rt_string_free(trimmed) == 0);
    if (rt_string_split) {
        i64 whole = text_of("ab"), part = slots(rt_string_split(whole, text_of("long")))[0];
        WANT(is_text(part, "ab", 2) && (part != whole || rt_string_free(part) == 0) && is_text(whole, "ab", 2));
    }
    /* A result is the argument itself, which stays, or a text of its own, which goes. */
    i64 whole = text_of("a b"), none = text_of(""), absent = text_of("zz"), one = rt_array_new_with_cap(INT(1));
    rt_array_push(one, whole);
    for (int i = 0; i < 9; i++) {
        i64 result = i == 0 ? rt_string_repeat(whole, 1) : i == 1 ? rt_string_replace(whole, absent, none)
            : i == 2 ? rt_strcat_tagged(whole, none) : i == 3 ? rt_strcat_tagged(none, whole)
            : i == 4 ? rt_string_concat(whole, none) : i == 5 ? rt_array_join_any(one, none)
            : i == 6 ? rt_string_to_lower(whole) : i == 7 ? rt_string_trim(whole) : rt_string_replace(whole, none, absent);
        if (!is_text(result, "a b", 3) || rt_string_free(result) != (result != whole)) return 30 + i;
        text_of("new"); text_of("");
        if (!is_text(whole, "a b", 3) || !is_text(none, "", 0)) return 40 + i;
    }
    i64 last = text_of("last"); /* the newest block, which a bump heap could take back */
    WANT(rt_string_free(rt_string_replace(last, absent, none)) == 0 && is_text(last, "last", 4));
    /* A bump heap can take back its newest block only. */
    i64 under = text_of("under"), top = text_of("top");
#ifdef __riscv
    WANT(rt_string_free(under) == 0 && is_text(under, "under", 5) && is_text(top, "top", 3));
#else
    WANT(rt_string_free(under) == 1 && is_text(top, "top", 3));
#endif
    i64 first = text_of("a text for each round");
    WANT(rt_string_free(first) == 1);
    for (int i = 0; i < 10000; i++) if (text_of("a text for each round") != first || rt_string_free(first) != 1) return 90;
    return 0;
}
void check_release(void) { leave(release()); }
#endif
/* Whoever writes into one is stopped. */
void check_letter_write(void)
{
    volatile char *data = (volatile char *)text_at(letter('A')) + sizeof(text_len);
    data[0] = 'B';
    leave(1);
}
#endif

/* The same for the riscv64 runtime of kernel/arch, which has few text functions and no
 * shared letters: a text of one byte is its own there. A hash follows the length. */
#ifdef RELEASE_FREESTANDING
extern i64 rt_string_free(i64 text), rt_string_unscoped(i64 text), rt_string_release_fresh(i64 text, i64 unscoped);
extern i64 rt_string_new(i64 bytes, i64 len), rt_string_concat(i64 a, i64 b), rt_string_trim(i64 text);
extern i64 rt_to_string(i64 value), rt_value_to_string(i64 value), rt_string_split(i64 text, i64 separator);
extern i64 rt_array_get(i64 array, i64 index), rt_array_new(i64 capacity);
static i64 own_text(const char *text) { i64 n = 0; while (text[n]) n++; return rt_string_new((i64)text, n); }
static int reads(i64 text, const char *want)
{
    const unsigned char *t = (const unsigned char *)(u64)(text & ~7LL);
    u64 n = 0;
    while (want[n]) n++;
    if ((text & 7) != 1 || t[0] != 1 || *(const u64 *)(t + 8) != n) return 0;
    for (u64 i = 0; i <= n; i++) if (t[TEXT_DATA + i] != (unsigned char)want[i]) return 0;
    return 1;
}
static int release_freestanding(void)
{
    static const struct { unsigned type, size; u64 len, hash; char data[8]; } outside __attribute__((aligned(8))) = { 1, 28, 4, 0, "none" };
    int step = 0;
    map_heap();
    i64 kept = own_text("kept"), gone = own_text("gone");
    WANT(rt_string_unscoped(gone) == 1 && rt_string_unscoped(3) == 0);
    WANT(rt_string_release_fresh(gone, 0) == 0 && reads(gone, "gone"));
    WANT(rt_string_free(gone + 8) == 0 && rt_string_free(gone - 1) == 0 && rt_string_free(kept) == 0);
    WANT(reads(gone, "gone") && reads(kept, "kept"));
    WANT(rt_string_release_fresh(gone, 1) == 1 && rt_string_free(gone) == 0);
    WANT(own_text("next") == gone && reads(gone, "next") && reads(kept, "kept"));
    WANT(rt_string_free(0) == 0 && rt_string_free(3) == 0 && rt_string_free(9) == 0 && rt_string_free(-7) == 0);
    WANT(rt_string_free((i64)&outside | 1) == 0 && rt_string_free(rt_array_new(4)) == 0);
    /* The newest text, handed back unchanged or kept in an array: it has a second holder. */
    i64 same = own_text("same");
    WANT(rt_to_string(same) == same && rt_string_free(same) == 0 && reads(same, "same"));
    same = own_text("again");
    WANT(rt_value_to_string(same) == same && rt_string_free(same) == 0 && reads(same, "again"));
    i64 none = own_text("");
    i64 parts = rt_string_split(own_text("part"), none), part = rt_array_get(parts, 0);
    WANT(rt_string_free(part) == 0 && reads(part, "part"));
    /* Every length gives its whole block back, and a new text is not its argument. */
    static const char *const words[] = { "", "1", "1234567", "12345678", "123456789" };
    for (int i = 0; i < 5; i++) {
        i64 word = own_text(words[i]), copy = rt_string_trim(word), more = rt_string_concat(word, none);
        WANT(copy != word && more != word && reads(more, words[i]));
        WANT(rt_string_free(more) == 1 && rt_string_free(more) == 0 && reads(word, words[i]) && reads(copy, words[i]));
        WANT(own_text(words[i]) == more);
    }
    i64 first = own_text("a text for each round");
    WANT(rt_string_free(first) == 1);
    for (int i = 0; i < 10000; i++) if (own_text("a text for each round") != first || rt_string_free(first) != 1) return 90;
    return 0;
}
void check_release_freestanding(void) { leave(release_freestanding()); }
#endif

#if defined(JOINS) || defined(JOIN_ARRAY)
/* A joined text takes one block, not one for every step: 200 texts of 100 bytes
 * left 4 MB behind. */
static int join(void)
{
    int step = 0;
    i64 none = rt_array_new_with_cap(INT(4)), some = rt_array_new_with_cap(INT(4));
    i64 comma = rt_string_from_cstr(", "), empty = rt_string_from_cstr("");
    WANT(is_text(JOIN(none, comma), "", 0));
    WANT(is_text(JOIN(3, comma), "", 0));
    rt_array_push(some, rt_string_from_cstr("ab"));
    WANT(is_text(JOIN(some, comma), "ab", 2));
    rt_array_push(some, empty); rt_array_push(some, INT(42)); rt_array_push(some, rt_string_from_cstr("\xc3\xa9"));
#ifdef JOIN_TEXTS_ONLY /* riscv64: a number adds nothing */
#define NUMBER ""
#else
#define NUMBER "42"
#endif
    WANT(is_text(JOIN(some, comma), "ab, , " NUMBER ", \xc3\xa9", 10 + sizeof(NUMBER) - 1));
    WANT(is_text(JOIN(some, empty), "ab" NUMBER "\xc3\xa9", 4 + sizeof(NUMBER) - 1));
    WANT(is_text(JOIN(some, INT(7)), "ab" NUMBER "\xc3\xa9", 4 + sizeof(NUMBER) - 1));
    WANT(is_text(JOIN(some, some), "ab" NUMBER "\xc3\xa9", 4 + sizeof(NUMBER) - 1));
    i64 many = rt_array_new_with_cap(INT(200));
    static char hundred[101];
    for (int i = 0; i < 100; i++) hundred[i] = 'x';
    for (int i = 0; i < 200; i++) rt_array_push(many, rt_string_from_cstr(hundred));
    /* The heaps hand out rising addresses. */
    i64 before = rt_string_from_cstr("aa"), all = JOIN(many, empty), after = rt_string_from_cstr("bb");
    WANT(*(const text_len *)text_at(all) == 20000);
    WANT(after - before > 20000 && after - before < 40000);
    return 0;
}
/* 4097 parts of 1 MiB: the length, cut to 32 bits, would be 1 MiB. Not on x86_64
 * and arm64: their heaps report a large request on the serial port first. */
void check_join_long(void)
{
    static char page[4097]; /* the longest text of the riscv64 runtime */
    for (int i = 0; i < 4096; i++) page[i] = 'x';
    i64 pages = rt_array_new_with_cap(INT(256)), parts = rt_array_new_with_cap(INT(4097));
    i64 empty = rt_string_from_cstr("");
    for (int i = 0; i < 256; i++) rt_array_push(pages, rt_string_from_cstr(page));
    i64 mega = JOIN(pages, empty);
    for (int i = 0; i < 4097; i++) rt_array_push(parts, mega);
    JOIN(parts, empty);
    leave(1);
}
void check_join(void) { leave(join()); }
#endif
