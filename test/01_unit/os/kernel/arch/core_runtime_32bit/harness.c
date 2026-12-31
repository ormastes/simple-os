/* What the probe needs beside the boot file and the core runtime: three arrays in
 * the layout of baremetal_arrays.h, the functions that the riscv32 boot file does not
 * have yet, and the report on the serial line. */
#include <stdint.h>

#if defined(__riscv)
#define UART ((volatile uint8_t *)0x10000000u)
static void put(char c) { while (!(UART[5] & 0x20)) { } UART[0] = (uint8_t)c; }
#else
#if defined(__arm__)
#define UART ((volatile uint32_t *)0x09000000u)
static void put(char c) { while (UART[6] & 0x20) { } UART[0] = (uint8_t)c; }
#else
static void put(char c)
{
    uint8_t ready;
    do { __asm__ volatile("inb %%dx, %%al" : "=a"(ready) : "d"((uint16_t)0x3fd)); } while (!(ready & 0x20));
    __asm__ volatile("outb %%al, %%dx" : : "a"((uint8_t)c), "d"((uint16_t)0x3f8));
}
#endif
#endif
typedef struct { uint32_t type, size, len, cap, data; uint64_t items[2] __attribute__((aligned(8))); } Array;
#define ARRAY(a, b) { 2, sizeof(Array), 2, 2, 0, { a, b } }
#define HANDLE(x) ((x).data = (uint32_t)(uintptr_t)(x).items, (uint32_t)(uintptr_t)&(x) | 1u)

/* Every item is a tagged integer, in the typed word arrays too. */
#define WORD(x) ((x) << 3)
static Array ints __attribute__((aligned(8))) = ARRAY(11u << 3, 22u << 3);
static Array words32 __attribute__((aligned(8))) = ARRAY(WORD(33u), WORD(44u));
static Array words64 __attribute__((aligned(8))) = ARRAY(WORD(55u), WORD(66u));
static uint32_t checks, failures;

static void line(const char *s) { while (*s) put(*s++); put('\n'); }
static void number(const char *name, uint32_t v)
{
    while (*name) put(*name++);
    for (int i = 28; i >= 0; i -= 4) put("0123456789abcdef"[(v >> i) & 15]);
    put('\n');
}

uint32_t probe_ints(void) { return HANDLE(ints); }
uint32_t probe_words32(void) { return HANDLE(words32); }
uint32_t probe_words64(void) { return HANDLE(words64); }

void probe_text(const char *s)
{
    const char *want = "hello";
    checks++;
    line(s);
    while (*want && *s == *want) { s++; want++; }
    if (*s != *want) { failures++; line("[core] WRONG text"); }
}
#if defined(__arm__)
static void arm32_checks(void);
#else
int64_t rt_bytes_u8_at(uint32_t a, int64_t i);
static void byte_checks(void);
#endif
#if !defined(__riscv)
static void index_checks(void);
#endif
static void negative_checks(void);
static void value_checks(void);
int64_t rt_any_cast_int_checked(int64_t value, int64_t target);
int64_t rt_string_index_char(int64_t text, int64_t index);
static void clock_checks(void);
#if defined(__i386__)
static void sse_checks(void);
#endif
void probe_check(int64_t id, int64_t got, int64_t want)
{
    if (id == 0) {
#if defined(__arm__)
        arm32_checks();
#else
        byte_checks();
#endif
#if !defined(__riscv)
        index_checks();
#endif
        negative_checks();
        value_checks();
        clock_checks();
#if defined(__i386__)
        sse_checks();
#endif
        number("[core] checks=", checks);
        number("[core] failures=", failures);
        line("[core] end");
        return;
    }
    checks++;
    if (got == want) return;
    failures++;
    number("[core] WRONG id=", (uint32_t)id);
    number("[core]       got=", (uint32_t)got);
}

#if defined(__riscv)
const char *rt_interp_cstr(int64_t v)
{
    const uint32_t *s = (const uint32_t *)(uintptr_t)((uint32_t)v & ~7u);
    return ((uint32_t)v & 7) == 1 && s[0] == 1 ? (const char *)&s[3] : "(no text)";
}
#endif
/* Which stop to try is an address that the linker gets on its command line. */
extern char probe_stop_id[] __attribute__((weak));
int64_t probe_stop(void) { return (int64_t)(uintptr_t)probe_stop_id; }
#if defined(__riscv)
uint64_t rt_string_new(uintptr_t data, int64_t len);
#else
uint64_t rt_string_new(uint64_t data, uint64_t len);
#endif
uint64_t rt_assert(uint64_t condition);
void rt_panic(const char *text, int64_t len);
uint64_t rt_assert_eq(uint64_t a, uint64_t b);
uint64_t rt_assert_ne(uint64_t a, uint64_t b);
void rt_abort(uint64_t message);
#if !defined(__riscv)
uint64_t rt_map_new(void); /* one of the functions without a body */
#endif
static char zeros[5000];
#if defined(__i386__)
/* Timer ticks that write to the serial line: none may show up inside a message. */
static volatile uint32_t ticks;
static uint32_t idt[2 * 256];
static void port(uint16_t p, uint8_t v) { __asm__ volatile("outb %%al, %%dx" : : "a"(v), "d"(p)); }
__attribute__((used)) void probe_tick(void) { ticks++; put('!'); port(0x20, 0x20); }
__attribute__((naked)) static void tick(void) { __asm__("pusha; cld; call probe_tick; popa; iret"); }
static void start_ticks(void)
{
    struct { uint16_t limit; uint32_t base; } __attribute__((packed)) table = { sizeof(idt) - 1, (uint32_t)idt };
    uint16_t cs;
    __asm__ volatile("mov %%cs, %0" : "=r"(cs));
    idt[2 * 32] = ((uint32_t)cs << 16) | ((uint32_t)tick & 0xffffu);
    idt[2 * 32 + 1] = ((uint32_t)tick & 0xffff0000u) | 0x8e00u;
    port(0x20, 0x11); port(0x21, 32); port(0x21, 4); port(0x21, 1); port(0x21, 0xfe);
    port(0xa1, 0xff);
    port(0x43, 0x34); port(0x40, 1193 & 255); port(0x40, 1193 >> 8); /* 1000 a second */
    __asm__ volatile("lidt %0; sti" : : "m"(table));
    while (ticks < 3) { }
    line("");
}
#else
static void start_ticks(void) { }
#endif
/* The stops that no compiled program asks for. Calls that must return come first. */
void probe_c_stop(int64_t id)
{
    rt_assert(1); rt_assert(8); rt_assert(11);
    rt_assert_eq(24, 24); rt_assert_ne(24, 32);
    line("[core] passed");
    if (id == 5) rt_abort(rt_string_new((uint32_t)(uintptr_t)"no disk", 7));
    if (id == 6) rt_assert(0);
    if (id == 7) rt_assert(19);
    if (id == 8) rt_assert(3);
    if (id == 9) rt_assert_eq(24, 32);
    if (id == 10) rt_assert_ne(24, 24);
    for (uint32_t i = 0; i < sizeof(zeros); i++) zeros[i] = '0';
    if (id == 12) rt_panic(zeros, (int64_t)(((uint64_t)0xdeadbeefu << 32) | 9u));
    if (id == 13) rt_string_index_char(rt_string_new((uint32_t)(uintptr_t)"h\xc3\xa9", 3), 2);
    static const struct { uint32_t type, size, id, which; } option __attribute__((aligned(8))) = { 7, 24, 1, 0 };
    if (id == 14) rt_any_cast_int_checked(3, 64);
    if (id == 15) rt_any_cast_int_checked(rt_string_new((uint32_t)(uintptr_t)"12", 2), 64);
    if (id == 16) rt_any_cast_int_checked((int64_t)((uint32_t)(uintptr_t)&option | 1u), 64);
#if !defined(__riscv)
    if (id == 17) rt_map_new();
#endif
    if (id == 18) { start_ticks(); rt_panic(zeros, 4000); }
}
void probe_went_on(void) { line("[core] went on"); line("[core] end"); for (;;) { } }

#if defined(__arm__)
/* The compiler passes a text or an array as one register. The next one is undefined;
 * here it is not zero. */
#define DIRTY(x) (0xdeadbeef00000000u | (uint32_t)(x))
uint64_t rt_array_new_with_cap(uint64_t cap);
int64_t rt_string_char_count(uint64_t s);
int64_t rt_string_parse_int(uint64_t s);
uint64_t rt_bytes_from_raw(uint64_t data, int64_t len);
uint64_t rt_bytes_to_text(uint64_t a);
int64_t rt_array_fill_span(uint64_t a, int64_t at, int64_t count, int64_t value);
int8_t rt_typed_words_u64_push(uint64_t a, int64_t v);
int8_t rt_typed_words_u64_set(uint64_t a, int64_t i, int64_t v);
int64_t rt_typed_words_u64_at(uint64_t a, int64_t i);
uint64_t rt_typed_words_u32_push(uint64_t a, int64_t v);
int64_t rt_typed_words_u32_at(uint64_t a, int64_t i);
uint64_t rt_raw_i64_to_string(int64_t v);
uint32_t rt_strcat_tagged(uint32_t a, uint32_t b);
int64_t rt_string_free(int64_t s);
int8_t rt_numeric_contains_u64(int64_t a, int64_t v);
int64_t rt_array_data_ptr(int64_t a);
int64_t rt_typed_bytes_u8_data_at(int64_t data, int64_t index);
int64_t rt_bytes_u8_at(uint64_t a, int64_t i);
uint64_t rt_array_get_byte_raw(uint64_t a, uint64_t i);
uint64_t rt_arm_array_get_byte_u32(uint64_t a, uint64_t i);
uint64_t rt_arm_array_get_u16_le(uint64_t a, uint64_t i);
uint64_t rt_arm_array_get_u32_le(uint64_t a, uint64_t i);
uint64_t rt_arm_array_len_u32(uint64_t a);
uint64_t rt_tuple_get(uint64_t t, uint64_t i);
uint64_t rt_arm_virtio_blk_set_mmio_base(uint64_t base);
uint64_t rt_arm_virtio_blk_read_sector_direct(uint64_t lba);

static uint32_t length(const char *s) { uint32_t n = 0; while (s[n]) n++; return n; }
static uint32_t text(const char *s) { return (uint32_t)rt_string_new((uint32_t)(uintptr_t)s, length(s)); }
static void check_text(int64_t id, uint64_t value, const char *want)
{
    const uint32_t *s = (const uint32_t *)(uintptr_t)((uint32_t)value & ~7u);
    const char *data = (const char *)&s[3];
    uint32_t n = length(want), same = ((uint32_t)value & 7) == 1 && s[0] == 1 && s[2] == n;
    for (uint32_t i = 0; same && i <= n; i++) same = data[i] == want[i];
    probe_check(id, same, 1);
}
static void arm32_checks(void)
{
    static const uint8_t bytes[2] = { 32, 72 };
    uint32_t a = (uint32_t)rt_array_new_with_cap(4u << 3), b;
    probe_check(20, rt_string_char_count(DIRTY(text("a\xe2\x82\xac" "b"))), 3);
    probe_check(21, rt_string_parse_int(DIRTY(text(" -42"))), -42 * 8);
    check_text(22, rt_bytes_to_text(DIRTY(rt_bytes_from_raw((uint32_t)(uintptr_t)bytes, 2))), " H");
    probe_check(23, rt_array_fill_span(DIRTY(HANDLE(ints)), 1, 1, 7), 1);
    probe_check(24, (int64_t)ints.items[1], 7 << 3);
    rt_typed_words_u64_push(DIRTY(a), 8);
    rt_typed_words_u64_push(DIRTY(a), -3);
    probe_check(25, rt_typed_words_u64_at(DIRTY(a), 0), 8);
    probe_check(26, rt_typed_words_u64_at(DIRTY(a), 1), -3);
    probe_check(27, rt_typed_words_u64_set(DIRTY(a), 1, 0x1000000008), 1);
    probe_check(28, rt_typed_words_u64_at(DIRTY(a), 1) == 0x1000000008, 1);
    probe_check(29, rt_typed_words_u64_set(DIRTY(a), 2, 1), 0);
    probe_check(30, rt_typed_words_u64_at(DIRTY(a), 2), 0);
    /* A plain word is never taken for an already encoded one: 40 is 5 << 3, 320 is 40 << 3. */
    rt_typed_words_u64_push(DIRTY(a), 40);
    rt_typed_words_u64_push(DIRTY(a), 320);
    probe_check(39, rt_typed_words_u64_at(DIRTY(a), 2), 40);
    probe_check(40, rt_typed_words_u64_at(DIRTY(a), 3), 320);
    probe_check(42, rt_numeric_contains_u64((int64_t)a, 320), 1);
    probe_check(43, rt_numeric_contains_u64((int64_t)a, 321), 0);
    /* The address of the items alone still leads to the length. */
    probe_check(44, rt_typed_bytes_u8_data_at(rt_array_data_ptr((int64_t)a) | 1, 2), 40);
    probe_check(45, rt_typed_bytes_u8_data_at(rt_array_data_ptr((int64_t)a) | 1, 4), 0);
    a = (uint32_t)rt_typed_words_u32_push(DIRTY(rt_array_new_with_cap(1u << 3)), 0xfffffff8);
    probe_check(31, rt_typed_words_u32_at(DIRTY(a), 0), 0xfffffff8);
    check_text(32, rt_raw_i64_to_string(0), "0");
    check_text(33, rt_raw_i64_to_string(1000), "1000");
    check_text(34, rt_raw_i64_to_string(INT64_MIN), "-9223372036854775808");
    check_text(35, rt_raw_i64_to_string(INT64_MAX), "9223372036854775807");
    a = text("ab");
    b = rt_strcat_tagged(a, text("cd"));
    check_text(36, b, "abcd");
    probe_check(37, rt_string_free(a), 0);
    check_text(38, rt_strcat_tagged(b, a), "abcdab");
    /* One byte more than an array can hold: nil, not a cut array. */
    probe_check(41, (int64_t)rt_bytes_from_raw((uint32_t)(uintptr_t)bytes, 0x100001), 3);
    /* A disk that never answers, played by memory, is asked once and marked as failed. */
    static volatile uint32_t disk[64];
    rt_arm_virtio_blk_set_mmio_base((uint32_t)(uintptr_t)disk);
    disk[0x50 / 4] = 7;
    uint32_t first = (uint32_t)rt_arm_virtio_blk_read_sector_direct(1), asked = disk[0x50 / 4] == 0;
    disk[0x50 / 4] = 7;
    probe_check(164, asked && first == 0xffffffffu && (disk[0x70 / 4] & 128), 1);
    probe_check(165, (uint32_t)rt_arm_virtio_blk_read_sector_direct(2) == 0xffffffffu && disk[0x50 / 4] == 7, 1);
    /* Past the end of an array, and for a value that is no array, the byte is 0. The
     * plain address of the header names the array too. */
    a = (uint32_t)rt_bytes_from_raw((uint32_t)(uintptr_t)bytes, 2);
    b = text("a text of some length, longer than its header");
    probe_check(146, rt_bytes_u8_at(DIRTY(a), 1), 72);
    probe_check(147, rt_bytes_u8_at(a - 1, 1), 72);
    probe_check(148, (int64_t)rt_arm_array_get_u16_le(DIRTY(a), 0), 0x4820);
    uint32_t seen = 0, others = 0;
    for (uint32_t i = 2; i < 30; i++)
        seen |= (uint32_t)(rt_bytes_u8_at(DIRTY(a), i) | rt_bytes_u8_at(a - 1, i) | (int64_t)rt_array_get_byte_raw(DIRTY(a), i << 3));
    probe_check(149, seen, 0);
    probe_check(150, (int64_t)rt_arm_array_get_u16_le(DIRTY(a), 1), 72);
    probe_check(151, (int64_t)rt_arm_array_get_u32_le(DIRTY(a), 0), 0x4820);
    probe_check(152, (int64_t)rt_arm_array_get_byte_u32(DIRTY(a), (uint64_t)1 << 32), 0);
    for (uint32_t i = 0; i < 4; i++)
        others |= (uint32_t)(rt_bytes_u8_at(DIRTY(b), i) | rt_bytes_u8_at(b - 1, i) | rt_bytes_u8_at(5 << 3, i) | rt_bytes_u8_at(3, i));
    probe_check(153, others, 0);
    probe_check(161, (int64_t)rt_arm_array_get_u16_le(DIRTY(a), ~(uint64_t)0), 0);
    probe_check(162, (int64_t)rt_arm_array_get_u32_le(DIRTY(a), ~(uint64_t)0), 0);
    probe_check(163, (int64_t)rt_tuple_get(DIRTY(a), ((uint64_t)1 << 32) + 1), 3);
    probe_check(154, (int64_t)(rt_arm_array_len_u32(DIRTY(a)) << 8 | rt_arm_array_len_u32(DIRTY(b))), 2 << 8);
}
#endif
#if !defined(__riscv)
/* An index of more than 32 bits names no item. */
uint64_t rt_index_get(uint64_t a, uint64_t i);
uint64_t rt_index_set(uint64_t a, uint64_t i, uint64_t v);
uint64_t rt_string_slice(uint64_t s, uint64_t start, uint64_t end);
static void index_checks(void)
{
    uint64_t far = (uint64_t)1 << 35; /* 2^32, tagged */
    uint32_t a = HANDLE(ints), hello = (uint32_t)rt_string_new((uint32_t)(uintptr_t)"hello", 5);
    probe_check(155, (int64_t)rt_index_get(a, 2 << 3), 3);
    probe_check(156, (int64_t)rt_index_get(a, far), 3);
    probe_check(157, (int64_t)rt_index_set(a, far, 72), 3);
    probe_check(158, (int64_t)ints.items[0], 11 << 3);
    probe_check(159, ((uint32_t *)((uint32_t)rt_string_slice(hello, 0, far) & ~7u))[2], 5);
    probe_check(160, ((uint32_t *)((uint32_t)rt_string_slice(hello, far, far + 8) & ~7u))[2], 0);
}
#endif
int64_t rt_time_now_unix_micros(void);
int64_t rt_time_now_ms(void);
void rt_thread_sleep(int64_t millis);
/* A number that the clock chip, which nothing else here uses, changes after every
 * CHIP_STEP microseconds: PL031, the CMOS clock, or Goldfish, which counts nanoseconds. */
#if defined(__riscv)
#define CHIP_STEP 1073741                        /* 2^30 ns */
#else
#define CHIP_STEP 1000000
#endif
static uint32_t chip_step(void)
{
#if defined(__arm__)
    return *(volatile uint32_t *)0x09010000u;
#elif defined(__riscv)
    return *(volatile uint32_t *)0x101000u >> 30;
#else
    uint8_t second;
    __asm__ volatile("outb %%al, $0x70; inb $0x71, %%al" : "=a"(second) : "a"((uint8_t)0));
    return second;
#endif
}
/* `took` microseconds must be `want`, or up to a tenth more. */
static void check_time(int64_t id, int64_t took, int64_t want)
{
    probe_check(id, took >= want && took * 10 <= want * 11 ? want : took, want);
}
static void clock_checks(void)
{
    uint32_t step = chip_step();
    while (chip_step() == step) { }
    int64_t start = rt_time_now_unix_micros(), millis = rt_time_now_ms();
    step = chip_step();
    while (chip_step() == step) { }
    int64_t took = rt_time_now_unix_micros() - start;
    /* The chip may tick a little early or late. */
    check_time(170, took + 50000, CHIP_STEP);
    check_time(171, (rt_time_now_ms() - millis) * 1000 + 50000, CHIP_STEP);
    start = rt_time_now_unix_micros();
    rt_thread_sleep(300);
    check_time(172, rt_time_now_unix_micros() - start, 300000);
}
#if defined(__i386__)
/* The call entry of programs gives back the SSE registers, whatever the kernel does with them. */
extern void x86_32_int80_probe_handler(void);
uint32_t rt_x86_32_fpu_save(uint32_t context);
uint32_t rt_x86_32_fpu_restore(uint32_t context);
static uint32_t last_argument, kernel_mxcsr;
static void use_registers(void)
{
    __asm__ volatile("pcmpeqd %xmm0, %xmm0; pcmpeqd %xmm7, %xmm7; fninit; fldz");
}
int32_t x86_32_dispatch_installed_syscall_abi(uint32_t id, uint32_t a, uint32_t b, uint32_t c,
                                              uint32_t d, uint32_t e, uint32_t f)
{
    __asm__ volatile("stmxcsr %0" : "=m"(kernel_mxcsr));
    use_registers();
    last_argument = f;
    return (int32_t)(id + a + 10 * b + 100 * c + 1000 * d + 10000 * e);
}
static void sse_checks(void)
{
    struct { uint16_t limit; uint32_t base; } __attribute__((packed)) table = { sizeof(idt) - 1, (uint32_t)idt };
    static uint8_t area[512] __attribute__((aligned(16)));
    uint32_t context[15] = { [14] = (uint32_t)area };
    uint32_t low = 0x12345678, seven = 0x9abcdef0, got_low, got_seven, answer, odd = 0x3f80;
    int32_t one = 0;
    uint16_t cs;
    __asm__ volatile("mov %%cs, %0" : "=r"(cs));
    idt[2 * 128] = ((uint32_t)cs << 16) | ((uint32_t)x86_32_int80_probe_handler & 0xffffu);
    idt[2 * 128 + 1] = ((uint32_t)x86_32_int80_probe_handler & 0xffff0000u) | 0x8e00u;
    __asm__ volatile("lidt %0" : : "m"(table));
    last_argument = 1;
    __asm__ volatile("ldmxcsr %0" : : "m"(odd));
    __asm__ volatile("movd %5, %%xmm0; movd %6, %%xmm7; fninit; fld1; int $0x80;"
                     "movd %%xmm0, %1; movd %%xmm7, %2; fistpl %3"
                     : "=a"(answer), "=m"(got_low), "=m"(got_seven), "=m"(one)
                     : "a"(900000), "m"(low), "m"(seven), "b"(1), "c"(2), "d"(3), "S"(4), "D"(5) : "memory");
    probe_check(180, answer, 954321);
    probe_check(181, last_argument, 0);
    probe_check(182, got_low, low);
    probe_check(183, got_seven, seven);
    probe_check(184, one, 1);
    __asm__ volatile("stmxcsr %0" : "=m"(answer));
    probe_check(186, kernel_mxcsr, 0x1f80);
    probe_check(187, answer, odd);
    __asm__ volatile("movd %0, %%xmm7" : : "m"(seven));
    rt_x86_32_fpu_save((uint32_t)context);
    use_registers();
    rt_x86_32_fpu_restore((uint32_t)context);
    __asm__ volatile("movd %%xmm7, %0" : "=m"(got_seven));
    probe_check(185, got_seven, seven);
}
#endif
int64_t rt_array_free(uint32_t a) { (void)a; return 0; }
/* The compiler of 2026-12-24 calls neither function for an integer array. */
int8_t rt_array_insert(uint64_t a, int64_t i, uint64_t v);
int64_t probe_insert(uint32_t a, int64_t i, int64_t v) { return rt_array_insert(a, i, (uint64_t)v << 3); }
int64_t rt_array_last_index_of(uint64_t a, uint64_t v);
int64_t probe_last_index_of(uint32_t a, int64_t v) { return rt_array_last_index_of(a, (uint64_t)v << 3); }
#if !defined(__arm__)
static void byte_checks(void)
{
    /* The probe has set this item to 23 before. */
    probe_check(46, rt_bytes_u8_at(HANDLE(ints), 1), 23);
    probe_check(47, rt_bytes_u8_at(HANDLE(ints), -1), 23);
    probe_check(48, rt_bytes_u8_at(HANDLE(ints), 2), 0);
}
#endif
/* The table of test/03_system/os/runtime_array, which every runtime answers. */
int negative_index_table(
#if defined(__arm__)
    uint64_t a,
#else
    uint32_t a,
#endif
    volatile uint64_t *items, uint64_t text);
static uint32_t wrong_indexes;
void negative_index_wrong(const char *what, int64_t index)
{
    wrong_indexes++;
    line(what);
    number("[core]       at=", (uint32_t)index);
}
static void negative_checks(void)
{
    static struct { uint32_t type, size, len, cap, data; uint64_t items[8] __attribute__((aligned(8))); } five
        __attribute__((aligned(8))) = { 2, sizeof(five), 5, 8, 0, { 1u << 3, 2u << 3, 3u << 3, 4u << 3, 5u << 3 } };
#if defined(__riscv)
    uint64_t letters = 0; /* no rt_index_get in this kernel */
    int rows = 9;
#else
    uint64_t letters = rt_string_new((uint32_t)(uintptr_t)"abcde", 5);
#if defined(__arm__)
    int rows = 14;
#else
    int rows = 12;
#endif
#endif
    probe_check(166, negative_index_table(HANDLE(five), five.items, letters), rows);
    probe_check(167, wrong_indexes, 0);
}

/* A character of a text comes back as (2^40 | code) in a word with tag 3. */
int8_t rt_value_is_unit(int64_t value);
int64_t rt_alloc(int64_t size);
void rt_free(int64_t place);
int64_t rt_object_unscoped(int64_t value);
int64_t rt_object_release_ok(int64_t token);
static void value_checks(void)
{
    static const struct { uint32_t type, size, len; char data[9]; } word __attribute__((aligned(8))) = { 1, 21, 7, "h\xc3\xa9\xe2\x82\xacP" };
    static const uint32_t unit[2] __attribute__((aligned(8))) = { 0x554E5431u, 8 };
    int64_t text = (int64_t)((uint32_t)(uintptr_t)&word | 1u);
    probe_check(128, rt_string_index_char(text, 0), (((int64_t)1 << 40 | 'h') << 3) | 3);
    probe_check(129, rt_string_index_char(text, 1), (((int64_t)1 << 40 | 0xe9) << 3) | 3);
    probe_check(130, rt_string_index_char(text, 2), (((int64_t)1 << 40 | 0x20ac) << 3) | 3);
    probe_check(131, rt_string_index_char(text, -1), (((int64_t)1 << 40 | 'P') << 3) | 3);
    probe_check(132, rt_value_is_unit(text) + rt_value_is_unit(3) + rt_value_is_unit(9), 0);
    probe_check(133, rt_value_is_unit((int64_t)((uint32_t)(uintptr_t)unit | 1u)), 1);
    probe_check(135, rt_object_release_ok(rt_object_unscoped(text)), 1);
    probe_check(136, rt_object_release_ok(rt_object_unscoped(8)), 0);
    probe_check(137, rt_any_cast_int_checked((int64_t)0xC004000000000000ll | 2, 64), -2); /* -2.5 */
    probe_check(138, rt_any_cast_int_checked(0x43E0000000000000ll | 2, -64), (int64_t)0x8000000000000000ull); /* 2^63 */
    probe_check(139, rt_any_cast_int_checked((((int64_t)1 << 40 | 0x20ac) << 3) | 3, 64), 0x20ac);
    probe_check(140, rt_any_cast_int_checked(rt_string_new((uint32_t)(uintptr_t)"\xe2\x82\xac", 3), 64), 0x20ac);
    probe_check(141, rt_any_cast_int_checked(11, 64), 1);
    probe_check(142, rt_any_cast_int_checked(0x7FF8000000000000ll | 2, 64), 0); /* NaN */
    probe_check(143, rt_any_cast_int_checked((int64_t)0xFFF8000000000000ull | 2, 64), 0);
    probe_check(144, rt_any_cast_int_checked(0x7FF0000000000000ll | 2, 64), 0x7FFFFFFFFFFFFFFFll); /* infinity */
    /* These heaps take nothing back; a freed block must stay as it is. */
    int64_t *place = (int64_t *)(uintptr_t)rt_alloc(40);
    place[0] = 7;
    rt_free((int64_t)(uintptr_t)place);
    probe_check(134, rt_alloc(40) != (int64_t)(uintptr_t)place && place[0] == 7, 1);
}
