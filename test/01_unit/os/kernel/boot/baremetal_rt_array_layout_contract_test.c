/* Contract harness for the x86_64 freestanding array runtime. Built by
 * baremetal_rt_array_layout_contract_test.shs together with the REAL function
 * bodies extracted from baremetal_stubs.c (array owner) and rt_extras.c.
 *
 * Arrays here use the layout compiled code inlines: u64 len @8, u64 cap @16,
 * items POINTER @24, tagged int slots. */
#include <setjmp.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef int64_t RuntimeValue;
#define TAG_HEAP 1ULL
#define INT(v) ((RuntimeValue)((uint64_t)(int64_t)(v) << 3))
#define PACKED 0x08

typedef struct { uint8_t type, gc_flags; uint16_t reserved; uint32_t size; uint64_t len; char data[32]; } Str;
typedef struct { uint8_t type, gc_flags; uint16_t reserved; uint32_t size; uint64_t len, cap; void *items; } Arr;

RuntimeValue rt_contains(RuntimeValue haystack, RuntimeValue needle);
RuntimeValue rt_slice(RuntimeValue c, RuntimeValue s, RuntimeValue e, RuntimeValue step);
RuntimeValue rt_bytes_to_text(RuntimeValue arr);
RuntimeValue rt_value_clone(RuntimeValue v);
RuntimeValue rt_tuple_new(RuntimeValue len);
RuntimeValue rt_tuple_set(RuntimeValue t, RuntimeValue i, RuntimeValue v);
int64_t rt_array_write_span(RuntimeValue dst, RuntimeValue src, int64_t dst_off, int64_t src_off, int64_t count);
int64_t rt_array_fill_span(RuntimeValue dst, int64_t dst_off, int64_t count, int64_t value);
RuntimeValue rt_array_min(RuntimeValue arr);
RuntimeValue rt_array_max(RuntimeValue arr);

static char serial[4096];
void serial_putchar(char c) { size_t n = strlen(serial); if (n + 1 < sizeof serial) { serial[n] = c; serial[n + 1] = 0; } }
void serial_puts(const char *s) { while (*s) serial_putchar(*s++); }

static int checks, fails;
#define CHECK(c) do { checks++; if (!(c)) { fails++; printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)

static void *box(void *p) { return (void *)((uintptr_t)p | TAG_HEAP); }
static RuntimeValue str(const char *s) {
    Str *r = calloc(1, sizeof *r); r->type = 1; r->len = strlen(s); strcpy(r->data, s);
    return (RuntimeValue)(uintptr_t)box(r);
}
/* detached != 0: items live in a separate allocation, as after a grow. */
static RuntimeValue arr(int n, int packed, int detached) {
    size_t payload = (size_t)n * (packed ? 1 : 8);
    Arr *a = calloc(1, sizeof *a + payload + 8);
    a->type = 2; a->gc_flags = packed ? PACKED : 0; a->len = a->cap = (uint64_t)n;
    a->items = detached ? calloc(1, payload + 8) : (void *)(a + 1);
    return (RuntimeValue)(uintptr_t)box(a);
}
static Arr *A(RuntimeValue v) { return (Arr *)((uintptr_t)v & ~(uintptr_t)7); }
static RuntimeValue *slots(RuntimeValue v) { return A(v)->items; }
static uint8_t *bytes(RuntimeValue v) { return A(v)->items; }

/* used by the extracted rt_extras.c bodies */
int64_t rt_map_has(RuntimeValue map, RuntimeValue key) { (void)map; (void)key; return 0; } /* no dicts here */
RuntimeValue rt_array_new(RuntimeValue cap) { (void)cap; RuntimeValue v = arr(64, 0, 0); A(v)->len = 0; return v; }
RuntimeValue rt_array_new_with_cap_u64(int64_t cap) { RuntimeValue v = rt_array_new(cap); A(v)->gc_flags |= 0x10; return v; }
int8_t rt_typed_words_u64_push(RuntimeValue v, int64_t w) { slots(v)[A(v)->len++] = w; return 1; }
RuntimeValue rt_bytes_alloc_packed_cap(RuntimeValue cap) { (void)cap; RuntimeValue v = arr(64, 1, 0); A(v)->len = 0; return v; }
int8_t rt_array_push(RuntimeValue v, RuntimeValue x) {
    if (A(v)->gc_flags & PACKED) bytes(v)[A(v)->len++] = (uint8_t)(x >> 3); else slots(v)[A(v)->len++] = x;
    return 1;
}
RuntimeValue rt_array_copy(RuntimeValue v) {
    int p = A(v)->gc_flags & PACKED; RuntimeValue r = arr((int)A(v)->len, p, 0);
    memcpy(A(r)->items, A(v)->items, A(v)->len * (p ? 1 : 8)); return r;
}

static void test_contains(void) {
    /* font_execution_plan_into's executable-target order: "cpu" is LAST. */
    static const char *order[] = {"cuda", "metal", "directx", "opencl", "vulkan", "rocm", "cpu"};
    for (int detached = 0; detached < 2; detached++) {
        RuntimeValue a = arr(7, 0, detached);
        for (int i = 0; i < 7; i++) slots(a)[i] = str(order[i]);
        for (int i = 0; i < 7; i++) CHECK(rt_contains(a, str(order[i])) == 1);
        CHECK(rt_contains(a, str("webgpu")) == 0);
        RuntimeValue one = arr(1, 0, detached);
        slots(one)[0] = str("cpu");
        CHECK(rt_contains(one, str("cpu")) == 1);
        CHECK(rt_contains(one, str("gpu")) == 0);
        RuntimeValue n = arr(3, 0, detached);
        slots(n)[0] = INT(10); slots(n)[1] = INT(20); slots(n)[2] = INT(30);
        CHECK(rt_contains(n, INT(30)) == 1);
        /* the header's cap word must never be compared as an element */
        A(n)->cap = (uint64_t)INT(99);
        CHECK(rt_contains(n, INT(99)) == 0);
        RuntimeValue p = arr(5, 1, detached);
        memcpy(bytes(p), "\x01\x02\x03\x04\x50", 5);
        CHECK(rt_contains(p, INT(0x50)) == 1);
        CHECK(rt_contains(p, INT(9)) == 0);
    }
    CHECK(rt_contains(arr(0, 0, 0), INT(0)) == 0);
    CHECK(rt_contains(str("simpleos"), str("leo")) == 1);
    /* A tuple is an array too. */
    RuntimeValue t = rt_tuple_new(3);
    rt_tuple_set(t, 0, INT(7)); rt_tuple_set(t, 1, str("mid")); rt_tuple_set(t, 2, str("cpu"));
    CHECK(rt_contains(t, INT(7)) == 1);
    CHECK(rt_contains(t, str("cpu")) == 1);
    CHECK(rt_contains(t, str("gpu")) == 0);
}

static void test_siblings(void) {
    RuntimeValue a = arr(5, 0, 1);
    for (int i = 0; i < 5; i++) slots(a)[i] = INT(100 + i);
    RuntimeValue s = rt_slice(a, 1, 4, 1);
    CHECK(A(s)->len == 3 && slots(s)[0] == INT(101) && slots(s)[2] == INT(103));
    RuntimeValue p = arr(4, 1, 0);
    memcpy(bytes(p), "abcd", 4);
    s = rt_slice(p, 2, 4, 1);
    CHECK(A(s)->len == 2 && (A(s)->gc_flags & PACKED) && memcmp(bytes(s), "cd", 2) == 0); /* stays packed */
    RuntimeValue b = arr(3, 0, 0);
    slots(b)[0] = INT('x'); slots(b)[1] = INT('y'); slots(b)[2] = INT('z');
    RuntimeValue tx = rt_bytes_to_text(b);
    CHECK(((Str *)A(tx))->len == 3 && memcmp(((Str *)A(tx))->data, "xyz", 3) == 0);
    RuntimeValue c = rt_value_clone(a);
    CHECK(c != a && A(c)->len == 5 && slots(c)[0] == INT(100) && slots(c)[4] == INT(104));
}

static jmp_buf stopped;
__attribute__((noreturn)) void rt_array_range_fail(void) { longjmp(stopped, 1); }

static void test_write_span(void) {
    /* FontAtlasPixels.write_glyph_rows: a [u32] glyph row into the atlas. */
    for (int detached = 0; detached < 2; detached++) {
        RuntimeValue atlas = arr(64, 0, detached), line = arr(4, 0, 0);
        for (int i = 0; i < 4; i++) slots(line)[i] = INT(0xFF000000u + (unsigned)i);
        CHECK(rt_array_write_span(atlas, line, 18, 0, 4) == 4); /* RAW count */
        CHECK(slots(atlas)[17] == 0 && slots(atlas)[22] == 0);
        for (int i = 0; i < 4; i++) CHECK(slots(atlas)[18 + i] == INT(0xFF000000u + (unsigned)i));
    }
    RuntimeValue o = arr(6, 0, 0);
    for (int i = 0; i < 6; i++) slots(o)[i] = INT(i);
    CHECK(rt_array_write_span(o, o, 1, 0, 5) == 5);      /* overlap, forward */
    CHECK(slots(o)[1] == INT(0) && slots(o)[5] == INT(4));
    CHECK(rt_array_write_span(o, o, 0, 1, 5) == 5);      /* overlap, backward */
    CHECK(slots(o)[0] == INT(0) && slots(o)[4] == INT(4));
    RuntimeValue p = arr(8, 1, 0), q = arr(8, 1, 1), w = arr(8, 0, 0);
    for (int i = 0; i < 8; i++) bytes(p)[i] = (uint8_t)(i * 8);
    CHECK(rt_array_write_span(q, p, 2, 1, 3) == 3);      /* packed -> packed */
    CHECK(bytes(q)[1] == 0 && bytes(q)[2] == 8 && bytes(q)[4] == 24 && bytes(q)[5] == 0);
    CHECK(rt_array_write_span(w, p, 0, 0, 8) == 8);      /* packed -> slots */
    CHECK(slots(w)[1] == INT(8) && slots(w)[7] == INT(56));
    memset(bytes(q), 0, 8);
    CHECK(rt_array_write_span(q, w, 0, 0, 8) == 8);      /* slots -> packed */
    CHECK(bytes(q)[1] == 8 && bytes(q)[7] == 56);
    /* refused spans write nothing, and never silently */
    RuntimeValue g = arr(4, 0, 0), src = arr(4, 0, 0);
    for (int i = 0; i < 4; i++) slots(src)[i] = INT(5);
    serial[0] = 0;
    CHECK(rt_array_write_span(g, src, 0, 0, 0) == 0);
    CHECK(serial[0] == 0);
    int64_t bad[][3] = {{1, 0, 4}, {0, 1, 4}, {-1, 0, 1}, {0, -1, 1}, {0, 0, 5}, {INT64_MAX, 0, 1}, {0, 0, INT64_MAX}};
    for (unsigned i = 0; i < sizeof bad / sizeof bad[0]; i++) {
        serial[0] = 0;
        CHECK(rt_array_write_span(g, src, bad[i][0], bad[i][1], bad[i][2]) == -1);
        CHECK(strstr(serial, "write_span") != NULL);
    }
    CHECK(rt_array_write_span(3, src, 0, 0, 1) == -1);
    CHECK(rt_array_write_span(g, 3, 0, 0, 1) == -1);
    for (int i = 0; i < 4; i++) CHECK(slots(g)[i] == 0);
}

static void test_fill_span(void) {
    RuntimeValue p = arr(8, 1, 0), w = arr(4, 0, 1);
    memset(bytes(p), 0xAA, 8);
    CHECK(rt_array_fill_span(p, 2, 4, 0) == 4);
    CHECK(bytes(p)[1] == 0xAA && bytes(p)[2] == 0 && bytes(p)[5] == 0 && bytes(p)[6] == 0xAA);
    CHECK(rt_array_fill_span(w, 1, 2, 9) == 2);
    CHECK(slots(w)[0] == 0 && slots(w)[1] == INT(9) && slots(w)[2] == INT(9) && slots(w)[3] == 0);
    /* a range that does not fit stops, and writes nothing */
    if (setjmp(stopped) == 0) { rt_array_fill_span(w, 3, 2, 1); CHECK(!"fill_span went on"); }
    CHECK(slots(w)[3] == 0);
    CHECK(rt_array_fill_span(3, 0, 1, 1) == -1);
    CHECK(rt_array_fill_span(w, 0, 0, 1) == 0);
}

static RuntimeValue flt(double d) { uint64_t u; memcpy(&u, &d, 8); return (RuntimeValue)((u & ~7ULL) | 2); }

static void test_min_max(void) {
    /* glyph outline bounds: [f64] with negative coordinates */
    static const double v[] = {3.25, -1.5, 12.0, -7.75, 0.0};
    RuntimeValue f = arr(5, 0, 1), n = arr(4, 0, 0), p = arr(3, 1, 0);
    for (int i = 0; i < 5; i++) slots(f)[i] = flt(v[i]);
    CHECK(rt_array_min(f) == flt(-7.75));
    CHECK(rt_array_max(f) == flt(12.0));
    slots(n)[0] = INT(4); slots(n)[1] = INT(-9); slots(n)[2] = INT(70); slots(n)[3] = INT(0);
    CHECK(rt_array_min(n) == INT(-9) && rt_array_max(n) == INT(70));
    bytes(p)[0] = 200; bytes(p)[1] = 3; bytes(p)[2] = 255;
    CHECK(rt_array_min(p) == INT(3) && rt_array_max(p) == INT(255));
    CHECK(rt_array_min(arr(0, 0, 0)) == 3 && rt_array_max(3) == 3);
}

int main(void) {
    setvbuf(stdout, NULL, _IONBF, 0);
    test_contains(); test_siblings(); test_write_span(); test_fill_span(); test_min_max();
    printf("%d checks, %d failures\n", checks, fails);
    return fails ? 1 : 0;
}
