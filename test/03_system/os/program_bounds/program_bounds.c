/* Feeds programs to the loader functions of a boot file, which program_bounds.shs
 * puts into loader.inc.c. A segment that needs more bytes than the file has is refused. */
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define FILE_BYTES 512u
static uint8_t file_[FILE_BYTES];
static void put(uint32_t at, uint64_t v, int n) { for (int i = 0; i < n; i++) file_[at + i] = (uint8_t)(v >> (8 * i)); }

#ifdef ARM64
typedef uint64_t RuntimeValue;
#define MACHINE 183
#define ROOM 0x6ff000u /* 7 MiB without the last page */
static uint8_t page[0x1000000]; /* two regions, so that a copy past one is no crash here */
static void serial_puts(const char *s) { (void)s; }
static void serial_put_dec(int64_t v) { (void)v; }
static uint64_t arm64_elf_len(RuntimeValue b) { (void)b; return FILE_BYTES; }
static uint64_t arm64_array_byte_at_raw_index(RuntimeValue b, uint64_t i) { (void)b; return i < FILE_BYTES ? file_[i] : 0; }
static RuntimeValue arm64_exec_image_or(RuntimeValue b) { return b; }
uint64_t arm64_last_elf_virtual_entry, arm64_last_elf_direct_entry;
static void arm64_sync_icache_range(uint64_t a, uint64_t n) { (void)a; (void)n; }
#include "loader.inc.c"
static int load(void) { memset(page, 0xaa, sizeof page); return (int)rt_arm_stage_elf64_load_image((uint64_t)(uintptr_t)page, 1); }
static int copied(void) { return page[0] != 0xaa; }
#define MEMORY page
#define GIVEN 4096u /* the pages that the program gets */
#define SECOND 0x100u
#else
#define MACHINE 243
#define ROOM 8192u
static unsigned char g_riscv_process_arena[2][8192];
static uint64_t g_riscv_process_entry[2], g_riscv_process_pid[2];
static uint32_t g_riscv_process_count;
static uint16_t rd16(const unsigned char *p) { return (uint16_t)(p[0] | p[1] << 8); }
static uint32_t rd32(const unsigned char *p) { return rd16(p) | (uint32_t)rd16(p + 2) << 16; }
static uint64_t rd64(const unsigned char *p) { return rd32(p) | (uint64_t)rd32(p + 4) << 32; }
static int bytes_contains(const unsigned char *p, uint32_t n, const char *m) { (void)p; (void)n; (void)m; return 1; }
#include "loader.inc.c"
static int load(void)
{
    memset(g_riscv_process_arena, 0xaa, sizeof g_riscv_process_arena);
    return riscv_load_elf_process(file_, FILE_BYTES, 0, "");
}
static int copied(void) { return g_riscv_process_arena[0][0] != 0xaa; }
#define MEMORY g_riscv_process_arena[0]
#define GIVEN 8192u
#define SECOND 64u /* segments follow each other without a gap */
#endif

static uint64_t second_at = 0x1040;
/* Two segments: the first is always right, the second has this offset and these sizes. */
static int answer(uint64_t offset, uint64_t filesz, uint64_t memsz)
{
    memset(file_, 0x5a, sizeof file_);
    memset(file_, 0, 176);
    memcpy(file_, "\177ELF\2\1\1", 7);
    put(16, 2, 2); put(18, MACHINE, 2); put(20, 1, 4); put(24, 0x1000, 8); put(32, 64, 8);
    put(52, 64, 2); put(54, 56, 2); put(56, 2, 2);
    for (uint32_t i = 0; i < 2; i++) {
        uint32_t ph = 64 + 56 * i;
        put(ph, 1, 4); put(ph + 4, 5, 4); put(ph + 48, 1, 8);
        put(ph + 8, i ? offset : 256, 8); put(ph + 16, i ? second_at : 0x1000, 8);
        put(ph + 32, i ? filesz : 64, 8); put(ph + 40, i ? memsz : 64, 8);
    }
    return load();
}
static int wrong;
static void refused(const char *what, uint64_t offset, uint64_t filesz, uint64_t memsz)
{
    int got = answer(offset, filesz, memsz);
    if (got == 0 && !copied()) return;
    printf("not refused before the first copy: %s\n", what);
    wrong++;
}
int main(void)
{
    if (answer(448, 64, 128) <= 0 || !copied()) { printf("a right program was refused\n"); wrong++; }
    if (answer(448, 64, ROOM - 64) <= 0) { printf("a program that just fits was refused\n"); wrong++; }
    second_at = 0x1100;
    if (answer(448, 64, 128) <= 0) { printf("a program with a gap was refused\n"); wrong++; }
    for (uint32_t i = 0; i < GIVEN; i++) {
        int filled = i < 64 || (i >= SECOND && i < SECOND + 64);
        if (MEMORY[i] != (filled ? 0x5a : 0)) { printf("old bytes are left at %u\n", i); wrong++; break; }
    }
    const uint8_t *memory = (const uint8_t *)MEMORY;
    if (memory[GIVEN] != 0xaa) { printf("bytes past the program were changed\n"); wrong++; }
    second_at = 0x10000000;
    if (answer(448, 0, 0) <= 0) { printf("a program with an empty segment far away was refused\n"); wrong++; }
#ifdef ARM64
    /* Nor does an empty segment below the program move its entry. */
    second_at = 0;
    uint64_t at = (uint64_t)(uintptr_t)page;
    if (answer(448, 0, 0) <= 0 || rt_arm_elf64_direct_entry(at, 1, 0x1000) != at ||
        rt_arm_elf64_direct_entry_bytes_ok(at, 1, 0x1000) != 1) { printf("an empty segment moved the entry\n"); wrong++; }
#endif
    second_at = 0x1040;
    refused("one byte more than its memory", 448, 64, ROOM - 63);
    refused("memory size wraps", 448, 64, UINT64_MAX - 15);
    refused("one byte past the end", 449, 64, 64);
    refused("starts at the end", 512, 1, 1);
    refused("larger than the file", 0, 600, 600);
    refused("end wraps to a small number", UINT64_MAX - 15, 32, 32);
    refused("file size above memory size", 256, 64, 32);
    return wrong != 0;
}
