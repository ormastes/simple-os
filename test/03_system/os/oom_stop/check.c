/* One entry point per check. Exit 0: the memory is all there. 77: the runtime
 * stopped through rt_heap_exhausted. Any other value: the number of the failed
 * step. A crash or a hang never counts as a stop. */
typedef long long i64;
typedef unsigned long long u64;
typedef __SIZE_TYPE__ size;
/* The runtimes differ in pointer or i64 results; ANY covers both here. */
#ifdef POINTER_RESULT
#define ANY void *
#else
#define ANY i64
#endif
extern ANY rt_alloc(i64 bytes);
extern ANY rt_alloc_zeroed(i64 bytes);
extern void *malloc(size bytes);
extern void *calloc(size count, size bytes);
extern void *realloc(void *p, size bytes);
extern i64 rt_array_new(i64 cap);
extern i64 rt_array_new_with_cap(i64 cap);
extern i64 rt_tuple_new(i64 len);
extern i64 rt_array_push(i64 array, i64 value);
extern i64 rt_array_repeat(i64 value, i64 count);
extern i64 rt_byte_array_new_len(i64 len);
extern i64 rt_string_new(i64 data, i64 len);
extern i64 rt_string_repeat(i64 text, i64 count);
extern i64 arc_box_init(i64 bytes);
extern i64 allocate_buffer(i64 bytes);

#define INT(v) ((i64)((u64)(v) << 3))
#define AT(v) ((unsigned char *)(size)((u64)(v) & ~7ULL))
#define WANT(cond) do { step++; if (!(cond)) return step; } while (0)
#define MIB (1LL << 20)

static i64 sys(i64 n, i64 a, i64 b, i64 c, i64 d, i64 e, i64 f)
{
#if defined(__x86_64__)
    i64 r;
    register i64 r10 __asm__("r10") = d; register i64 r8 __asm__("r8") = e; register i64 r9 __asm__("r9") = f;
    __asm__ __volatile__("syscall" : "=a"(r) : "0"(n), "D"(a), "S"(b), "d"(c), "r"(r10), "r"(r8), "r"(r9) : "rcx", "r11", "memory");
    return r;
#elif defined(__aarch64__)
    register i64 x0 __asm__("x0") = a; register i64 x1 __asm__("x1") = b; register i64 x2 __asm__("x2") = c;
    register i64 x3 __asm__("x3") = d; register i64 x4 __asm__("x4") = e; register i64 x5 __asm__("x5") = f;
    register i64 x8 __asm__("x8") = n;
    __asm__ __volatile__("svc 0" : "+r"(x0) : "r"(x1), "r"(x2), "r"(x3), "r"(x4), "r"(x5), "r"(x8) : "memory");
    return x0;
#elif defined(__riscv)
    register i64 a0 __asm__("a0") = a; register i64 a1 __asm__("a1") = b; register i64 a2 __asm__("a2") = c;
    register i64 a3 __asm__("a3") = d; register i64 a4 __asm__("a4") = e; register i64 a5 __asm__("a5") = f;
    register i64 a7 __asm__("a7") = n;
    __asm__ __volatile__("ecall" : "+r"(a0) : "r"(a1), "r"(a2), "r"(a3), "r"(a4), "r"(a5), "r"(a7) : "memory");
    return a0;
#else
    register int r0 __asm__("r0") = (int)a; register int r1 __asm__("r1") = (int)b; register int r2 __asm__("r2") = (int)c;
    register int r3 __asm__("r3") = (int)d; register int r4 __asm__("r4") = (int)e; register int r5 __asm__("r5") = (int)f;
    register int r7 __asm__("r7") = (int)n;
    __asm__ __volatile__("svc 0" : "+r"(r0) : "r"(r1), "r"(r2), "r"(r3), "r"(r4), "r"(r5), "r"(r7) : "memory");
    return r0;
#endif
}
#if defined(__x86_64__)
enum { EXIT = 60, MAP = 9 };
#elif defined(__arm__)
enum { EXIT = 1, MAP = 192 };
#else
enum { EXIT = 93, MAP = 222 };
#endif

static void leave(i64 code) { for (;;) sys(EXIT, code, 0, 0, 0, 0, 0); }
/* This file is linked first, so this one takes the place of the runtime's. */
void rt_heap_exhausted(size bytes) { leave(77); }
void rv64_stack_guard_check(void) {}

#ifdef __arm__
/* The x86_32 source has no reason to bring the helpers of an ARM compiler. */
extern void *memcpy(void *to, const void *from, size bytes);
extern void *memset(void *at, int value, size bytes);
#define HELPER __attribute__((weak)) void
HELPER __aeabi_memcpy(void *to, const void *from, size bytes) { memcpy(to, from, bytes); }
HELPER __aeabi_memcpy4(void *to, const void *from, size bytes) { memcpy(to, from, bytes); }
HELPER __aeabi_memcpy8(void *to, const void *from, size bytes) { memcpy(to, from, bytes); }
HELPER __aeabi_memset(void *at, size bytes, int value) { memset(at, value, bytes); }
HELPER __aeabi_memclr(void *at, size bytes) { memset(at, 0, bytes); }
HELPER __aeabi_memclr8(void *at, size bytes) { memset(at, 0, bytes); }
#endif

#ifdef LINKED_HEAP
/* What the linker script reserves; the test defines __heap_end behind it. */
__attribute__((aligned(4096))) unsigned char __heap_start[192 << 20];
#endif

static void map(i64 at, i64 bytes)
{
    /* read and write; private, fixed, anonymous. */
    if (sys(MAP, at, bytes, 3, 0x32, -1, 0) != at) leave(126);
}
static void begin(void)
{
#ifdef UART
    map(UART, 0x10000);
    ((volatile unsigned char *)(size)UART)[5] = 0x20; /* 16550: ready */
#endif
#ifdef FIXED_HEAP
    map(FIXED_HEAP, HEAP);
#endif
}

/* The whole block is usable: a neighbour does not lie inside it. */
static int whole(unsigned char *p, i64 bytes)
{
    int step = 0;
    WANT((size)p > 4096);
    p[0] = 0x5a; p[bytes / 2] = 0x5b; p[bytes - 1] = 0x5c;
    for (int k = 0; k < 4; k++) {
        unsigned char *q = AT(rt_alloc(4096));
        WANT((size)q > 4096);
        for (int i = 0; i < 4096; i++) q[i] = 0xff;
        WANT(q + 4096 <= p || q >= p + bytes);
    }
    WANT(p[0] == 0x5a && p[bytes / 2] == 0x5b && p[bytes - 1] == 0x5c);
    return 0;
}
static int alloc(void) { return whole(AT(rt_alloc(BIG)), BIG); }
static int zeroed(void)
{
    unsigned char *p = AT(rt_alloc_zeroed(BIG));
    if ((size)p <= 4096 || p[0] || p[BIG - 1]) return 50;
    return whole(p, BIG);
}
static int too_big(void) { rt_alloc(HEAP + 16); return 50; }
/* 64 bytes once the size is cut to 32 bits. */
static int wide(void) { rt_alloc((1LL << 32) + 64); return 50; }
static int negative(void) { rt_alloc(-64); return 50; }
static int product(void) { calloc(((size)-1) / 4 + 2, 4); return 50; }
static int wrap(void) { malloc((size)-8); return 50; }
static int full(void)
{
    for (i64 used = 0; used <= HEAP; used += MIB / 4)
        if ((size)AT(rt_alloc(MIB / 4)) <= 4096) return 50;
    return 51;
}

static int grow(void)
{
    int step = 0;
    unsigned char *p = malloc(8192);
    for (int i = 0; i < 8192; i++) p[i] = (unsigned char)(i * 7);
    p = realloc(p, BIG);
    for (int i = 0; i < 8192; i++) if (p[i] != (unsigned char)(i * 7)) return 50;
    WANT(whole(p, BIG) == 0);
    /* The last block of the heap: what lies behind it is not its content. */
    unsigned char *q = malloc(64);
    for (int i = 0; i < 64; i++) q[i] = 0xa5;
    q = realloc(q, 256);
    WANT(q[0] == 0xa5 && q[63] == 0xa5);
    WANT(q[64] != 0xa5 && q[255] != 0xa5);
    return 0;
}

static volatile i64 *slots(i64 array)
{
#ifdef INLINE_SLOTS
    return (volatile i64 *)(AT(array) + 16);
#elif defined(ITEMS_PTR32)
    return (volatile i64 *)(size)*(volatile unsigned *)(AT(array) + 16);
#else
    return *(volatile i64 **)(AT(array) + 24);
#endif
}
static u64 length(i64 array)
{
#if defined(INLINE_SLOTS) || defined(ITEMS_PTR32)
    return *(volatile unsigned *)(AT(array) + 8);
#else
    return *(volatile u64 *)(AT(array) + 8);
#endif
}
/* Compiled code takes the result as the array where the array itself moves. With
 * ITEMS_PTR32 it ignores the result: the header must stay. */
static i64 push(i64 a, i64 v)
{
#ifdef MOVING
    return rt_array_push(a, v);
#elif defined(ITEMS_PTR32)
    rt_array_push(a, v);
    return a;
#else
    return (rt_array_push(a, v) & 0xff) == 1 ? a : 0;
#endif
}
static int pushes(void)
{
    i64 a = rt_array_new(0);
    for (i64 i = 0; i < PUSHES; i++) {
        a = push(a, INT(i));
        if ((size)AT(a) <= 4096) return 50;
    }
    if (length(a) != PUSHES) return 51;
    volatile i64 *s = slots(a);
    for (i64 i = 0; i < PUSHES; i++) if (s[i] != INT(i)) return 52;
    return 0;
}
static int push_full(void)
{
    i64 a = rt_array_new(0);
    for (i64 i = 0; i <= HEAP / 8; i++) {
        a = push(a, INT(i));
        if (length(a) != (u64)i + 1) return 50;
    }
    return 51;
}
static int fill(void)
{
    i64 a = rt_array_repeat(INT(7), PUSHES);
    if ((size)AT(a) <= 4096) return 50;
    if (length(a) != PUSHES) return 51;
    volatile i64 *s = slots(a);
    for (i64 i = 0; i < PUSHES; i++) if (s[i] != INT(7)) return 52;
    return 0;
}
static int fill_full(void) { rt_array_repeat(INT(7), HEAP / 8 + 1); return 50; }
/* The byte count is 0 modulo 64 bits. */
static int fill_wrap(void) { rt_array_repeat(INT(7), 1LL << 61); return 50; }
/* These byte counts are small modulo 64 bits as well. */
static int new_wrap(void) { rt_array_new((1LL << 61) + 2); return 50; }
static int tuple_wrap(void) { rt_tuple_new((1LL << 61) + 2); return 50; }
static int cap_wrap(void) { rt_array_new_with_cap((1LL << 61) + 2); return 50; }
/* A length below zero is a mistake of the caller, not an empty value. */
static int less_array(void) { rt_array_new(-5); return 50; }
static int less_cap(void) { rt_array_new_with_cap(-5); return 50; }
static int less_tuple(void) { rt_tuple_new(-5); return 50; }
static int less_text(void) { rt_string_new((i64)(size)"abc", -5); return 50; }
static int less_bytes(void) { rt_byte_array_new_len(-5); return 50; }
static int bytes(void)
{
    i64 a = rt_byte_array_new_len(BYTES);
    if ((size)AT(a) <= 4096) return 50;
    if (length(a) != BYTES) return 51;
    unsigned char *s = (unsigned char *)slots(a);
    s[BYTES - 1] = 9;
    return whole(s, BYTES);
}
static int bytes_full(void) { rt_byte_array_new_len(1LL << 40); return 50; }

static int text(void)
{
    static const char abc[] = "abc";
    i64 r = rt_string_repeat(rt_string_new((i64)(size)abc, 3), REPEATS);
    if ((size)AT(r) <= 4096) return 50;
    const char *s = (const char *)AT(r) + TEXT_AT;
    i64 n = 0;
    while (s[n]) { if (s[n] != abc[n % 3]) return 51; n++; }
    return n == 3 * REPEATS ? 0 : 52;
}
#ifdef TEXT_BYTES
/* More bytes than the first array holds: none may be missing. */
extern i64 rt_text_to_bytes(i64 text);
static int text_bytes(void)
{
    i64 t = rt_string_repeat(rt_string_new((i64)(size)"abc", 3), 400000);
    return length(rt_text_to_bytes(t)) == 1200000 ? 0 : 50;
}
#endif
static int text_full(void)
{
    static const char abc[] = "abc";
    rt_string_repeat(rt_string_new((i64)(size)abc, 3), 1LL << 40);
    return 50;
}
static int box(void) { return whole(AT(arc_box_init(INT(2 * MIB))), 2 * MIB + 16); }
static int buffer(void) { return whole(AT(allocate_buffer(INT(BIG))), BIG); }

#ifdef __x86_64__
#define ALIGN __attribute__((force_align_arg_pointer))
#else
#define ALIGN
#endif
#define ENTRY(name) ALIGN void check_##name(void) { begin(); leave(name()); }
ENTRY(alloc) ENTRY(zeroed) ENTRY(too_big) ENTRY(wide) ENTRY(negative) ENTRY(product) ENTRY(wrap) ENTRY(full)
ENTRY(grow) ENTRY(pushes) ENTRY(push_full) ENTRY(fill) ENTRY(fill_full) ENTRY(fill_wrap)
ENTRY(new_wrap) ENTRY(tuple_wrap) ENTRY(cap_wrap)
ENTRY(less_array) ENTRY(less_cap) ENTRY(less_tuple) ENTRY(less_text) ENTRY(less_bytes)
#ifdef TEXT_BYTES
ENTRY(text_bytes)
#endif
ENTRY(bytes) ENTRY(bytes_full) ENTRY(text) ENTRY(text_full) ENTRY(box) ENTRY(buffer)
