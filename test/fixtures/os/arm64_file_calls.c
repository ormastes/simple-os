/* What a program sees of its files in memory, asked with real system calls.
 * The program runs a list of calls that the kernel side wrote into its data
 * page and leaves; the kernel side then compares the answers.
 * Built and judged by scripts/check/check-arm64-file-calls.shs. */
#include STUBS_FILE

/* The kernel refuses every path when no permission owner is linked. */
int64_t spl_shim_file_path_authorize(uint64_t operation, uint64_t user_path, uint64_t len, uint64_t flags,
                                     uint64_t out, uint64_t cap)
{
    (void)operation;
    (void)flags;
    return svc_copy_path(user_path, len, (char *)(uintptr_t)out, cap) < 0 ? -14 : (int64_t)len;
}

/* The owner of the mounted disk says that everything is durable and counts. */
static int syncs;
int64_t spl_shim_file_capability_check(uint64_t id, uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3, uint64_t a4)
{
    (void)id; (void)a0; (void)a1; (void)a2; (void)a3; (void)a4;
    return 0;
}
int64_t spl_syscall_admit(uint64_t id, uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3, uint64_t a4)
{
    (void)id; (void)a0; (void)a1; (void)a2; (void)a3; (void)a4;
    return 0;
}
int64_t spl_handle_file_sync(uint64_t fd, uint64_t a1, uint64_t a2, uint64_t a3, uint64_t a4, uint64_t a5)
{
    (void)fd; (void)a1; (void)a2; (void)a3; (void)a4; (void)a5;
    syncs++;
    return 0;
}

/* The program: one entry of 64 bytes for each call, a call number of -1 ends
 * the list. The first 8 bytes it reads from a file are kept with the answer. */
#define CALLS_VA 0x10000
#define ROOM_VA 0x11000
extern const unsigned char user_begin[], user_end[];
__asm__(
    ".pushsection .rodata.user,\"a\"\n.balign 4\nuser_begin:\n"
    "mov x19, #0x10000\nadd x20, x19, #0x1000\n"
    "1: ldr x8, [x19, #32]\ncmn x8, #1\nb.eq 2f\nstr xzr, [x20]\n"
    "ldp x0, x1, [x19]\nldp x2, x3, [x19, #16]\nsvc #0\n"
    "ldr x9, [x20]\nstp x0, x9, [x19, #40]\nadd x19, x19, #64\nb 1b\n"
    "2: mov x0, #0\nmov x8, #0\nsvc #0\nb .\n"
    "user_end:\n.popsection\n");

typedef struct { uint64_t a[4], nr; int64_t got; char read[8]; uint64_t unused; } Call;
static Call *calls;  /* the program's data page */
static char *room;   /* its second one: what it reads, then names and bytes to write */
static uint32_t count, room_used;
static struct { int64_t want; const char *bytes; uint32_t n; } wants[64];
static uint64_t program, pages;

static uint64_t text_at(const char *s)
{
    uint32_t n = (uint32_t)__builtin_strlen(s) + 1, at = room_used;
    __builtin_memcpy(room + at, s, n);
    room_used += n;
    return ROOM_VA + at;
}
static Call *call(uint64_t nr, uint64_t a0, uint64_t a1, uint64_t a2, int64_t want)
{
    Call *c = &calls[count];
    *c = (Call){ .a = { a0, a1, a2, 0 }, .nr = nr };
    wants[count].want = want;
    wants[count].bytes = 0;
    count++;
    return c;
}
#define RDONLY 0
#define WRONLY 1
#define RDWR 2
#define CREAT 64
#define EXCL 128
#define TRUNC 512
#define APPEND 1024
static void open_(const char *name, uint64_t flags, int64_t want) { call(30, text_at(name), __builtin_strlen(name), flags, want); }
static void unlink_(const char *name) { call(39, text_at(name), __builtin_strlen(name), 0, 0); }
static void rename_(const char *from, const char *to)
{
    call(44, text_at(from), __builtin_strlen(from), text_at(to), 0)->a[3] = __builtin_strlen(to);
}
static void write_(uint64_t fd, const char *s, int64_t want) { call(32, fd, text_at(s), __builtin_strlen(s), want); }
static void close_(uint64_t fd, int64_t want) { call(33, fd, 0, 0, want); }
static void cut(uint64_t fd, uint64_t size, int64_t want) { call(43, fd, size, 0, want); }
static void seek(uint64_t fd, uint64_t to, uint64_t whence, int64_t want) { call(46, fd, to, whence, want); }
static void read_(uint64_t fd, const char *bytes, uint32_t n)
{
    call(31, fd, ROOM_VA, 8, n);
    wants[count - 1].bytes = bytes;
    wants[count - 1].n = n;
}
/* From the start of the file. */
static void reads(uint64_t fd, const char *bytes, uint32_t n) { seek(fd, 0, 0, 0); read_(fd, bytes, n); }

static void say(int fine, const char *name)
{
    serial_puts(fine ? "\r\nFILES right " : "\r\nFILES WRONG ");
    serial_puts(name);
    serial_puts("\r\n");
}

static void begin(void) { count = 0; room_used = 16; }
/* Runs the list and says how it went. */
static int run(const char *name)
{
    calls[count].nr = UINT64_MAX;
    rt_arm64_record_user_handoff(0x1000, 0x12ff0, program);
    uint64_t left = rt_arm64_probe_recorded_user_handoff() == 1 ?
        arm64_enter_user_virtual(program, 0x1000, 0x12ff0, ARM64_MAIR_VALUE, ARM64_TCR_VALUE) : 1;
    for (uint32_t i = 0; i < count && !left; i++) {
        int same = calls[i].got == wants[i].want;
        for (uint32_t b = 0; same && wants[i].bytes && b < wants[i].n; b++) same = calls[i].read[b] == wants[i].bytes[b];
        if (same) continue;
        serial_puts("FILES call ");
        serial_put_dec(i + 1);
        serial_puts(" of the list answered ");
        serial_put_dec(calls[i].got);
        serial_puts(", expected ");
        serial_put_dec(wants[i].want);
        serial_puts("\r\n");
        left = 1;
    }
    if (!name) return !left;
    say(!left, name);
    return !left;
}
static int no_file_left(void)
{
    for (int i = 0; i < SVC_MAX_RAM_FILES; i++) if (g_svc_ram_files[i].used) return 0;
    return 1;
}

static void files(void)
{
    begin();
    open_("/ro", CREAT | RDWR, 3); write_(3, "ABCD", 4);
    open_("/ro", RDONLY, 4); write_(4, "x", -9); cut(4, 0, -9); call(69, 4, 3, 0, 0); reads(4, "ABCD", 4);
    open_("/ro2", CREAT | RDONLY, 5); write_(5, "x", -9);
    run("a file opened for reading is only read");

    begin();
    open_("/wo", CREAT | WRONLY, 3); write_(3, "ABCD", 4); seek(3, 0, 0, 0);
    call(31, 3, ROOM_VA, 8, -9); call(69, 3, 3, 0, WRONLY);
    open_("/wo", WRONLY, 4); call(31, 4, ROOM_VA, 8, -9); write_(4, "x", 1);
    run("a file opened for writing is only written");

    begin();
    open_("/del", CREAT | RDWR, 3); write_(3, "ABCD", 4); open_("/del", RDONLY, 4); unlink_("/del");
    open_("/del", CREAT | RDWR, 5); reads(5, "", 0); write_(5, "wxyz", 4);
    reads(3, "ABCD", 4); reads(4, "ABCD", 4); write_(3, "EF", 2); reads(4, "ABCDEF", 6); reads(5, "wxyz", 4);
    close_(3, 0); reads(4, "ABCDEF", 6);
    run("a deleted file stays with those who have it open");

    begin();
    open_("/old", CREAT | RDWR, 3); write_(3, "ABCD", 4); open_("/new", CREAT | RDWR, 4); write_(4, "wxyz", 4);
    rename_("/new", "/old"); open_("/third", CREAT | RDWR, 5); write_(5, "1234", 4);
    reads(3, "ABCD", 4); open_("/old", RDONLY, 6); reads(6, "wxyz", 4); reads(5, "1234", 4);
    run("a replaced file stays with those who have it open");

    begin();
    open_("/zero", CREAT | RDWR, 3); write_(3, "ABCDEFGH", 8); cut(3, 1, 0); cut(3, 4, 0); reads(3, "A\0\0\0", 4);
    cut(3, 0, 0); seek(3, 6, 0, 6); write_(3, "xy", 2); reads(3, "\0\0\0\0\0\0xy", 8);
    run("new space in a file is zero");

    begin();
    open_("/size", CREAT | RDWR, 3); open_("/size", RDONLY, 4); write_(3, "ABCD", 4);
    read_(4, "ABCD", 4); seek(4, 0, 2, 4); cut(3, 2, 0); reads(4, "AB", 2); seek(3, 0, 1, 4);
    run("everybody who has a file open sees its size");

    begin();
    open_("/flags", CREAT | EXCL | RDWR, 3); write_(3, "ABCD", 4); open_("/flags", CREAT | EXCL | RDWR, -17);
    open_("/flags", CREAT | APPEND | WRONLY, 4); seek(4, 0, 0, 0); write_(4, "E", 1); reads(3, "ABCDE", 5);
    call(69, 4, 3, 0, WRONLY | APPEND); call(69, 4, 4, 0, 0); seek(4, 0, 0, 0); write_(4, "x", 1); reads(3, "xBCDE", 5);
    open_("/flags", TRUNC | WRONLY, 5); reads(3, "", 0);
    open_("/flags", TRUNC | RDONLY, -22); open_("/flags", 3, -22);
    run("exclusive, appending and emptying opens do so");

    begin();
    open_("/num", CREAT | RDWR, 3); write_(3, "ABCD", 4);
    seek(3, 1ULL << 32, 0, -75); seek(3, 0, 1, 4); seek(3, UINT64_MAX, 0, -22); seek(3, 0, 3, -22);
    close_((1ULL << 32) + 3, -9); call(31, (1ULL << 32) + 3, ROOM_VA, 8, -9); write_((1ULL << 32) + 3, "x", -9);
    cut((1ULL << 32) + 3, 0, -9); seek((1ULL << 32) + 3, 0, 0, -9); call(69, (1ULL << 32) + 3, 3, 0, -9);
    reads(3, "ABCD", 4);
    run("a number that is too large names no file and no place");

    int fine;
    begin();
    open_("/sync", CREAT | RDWR, 3); write_(3, "ABCD", 4); call(78, 3, 0, 0, -95);
    call(78, 9, 0, 0, 0); call(78, 10, 0, 0, -9); call(78, (1ULL << 32) + 11, 0, 0, -9); call(78, 11, 0, 0, 0);
    g_svc_fds[9].used = g_svc_fds[10].used = 1;       /* a file of the image, a file of another program */
    g_svc_fds[9].ram_index = g_svc_fds[10].ram_index = -1;
    g_svc_fds[9].owner_root = program;
    fine = run(0) && syncs == 1;
    say(fine, "fsync asks the owner of the mounted disk about its own files only");
    __builtin_memset(&g_svc_fds[10], 0, sizeof(g_svc_fds[10]));

    static const char *const names[] = { "/ro", "/ro2", "/wo", "/del", "/old", "/third", "/zero", "/size", "/flags", "/num", "/sync" };
    begin();
    for (unsigned i = 0; i < sizeof names / sizeof *names; i++) unlink_(names[i]);
    run("every file can be deleted");

    size_t before = _heap_state.live_bytes;
    fine = no_file_left();
    for (int round = 0; round < 40; round++) {
        begin();
        open_("/a", CREAT | RDWR, 3); write_(3, "ABCD", 4); close_(3, 0); unlink_("/a");
        open_("/b", CREAT | RDWR, 3); unlink_("/b");                      /* closed when the program leaves */
        open_("/c", CREAT | RDWR, 4); open_("/d", CREAT | RDWR, 5); rename_("/c", "/d"); unlink_("/d");
        fine &= run(0);
    }
    fine &= no_file_left() && _heap_state.live_bytes == before;
    say(fine, "deleted files give their memory back");
}

/* The registers of a disk that never answers. */
static volatile uint32_t disk[128];

static int start_disk(uint32_t entries)
{
    for (unsigned i = 0; i < 128; i++) disk[i] = 0;
    disk[0] = 0x74726976;
    disk[1] = 2;
    disk[2] = 2;
    disk[0x34 / 4] = entries;
    g_arm_virtio_blk_mmio_base = (uintptr_t)disk;
    g_simpleos_blk_ready = 0;
    return _simpleos_blk_bringup();
}
static void small_queue(void)
{
    uint64_t base = g_arm_virtio_blk_mmio_base;
    int fine = !start_disk(64) && disk[0x70 / 4] == (11 | 128) && !disk[0x44 / 4] && !disk[0x38 / 4] && !g_simpleos_blk_ready;
    fine &= start_disk(128) && disk[0x70 / 4] == 15 && disk[0x44 / 4] == 1 && disk[0x38 / 4] == 128;
    fine &= g_arm_virtio_blk_mmio_base == (uintptr_t)disk;
    g_arm_virtio_blk_mmio_base = base;
    say(fine, "a disk with too short a queue is refused, the selected one is used");
}

static void slow_disk(void)
{
    volatile uint16_t *asked = (volatile uint16_t *)(uintptr_t)(g_arm_virtq_storage + 2050);
    uint64_t base = g_arm_virtio_blk_mmio_base;
    g_arm_virtio_blk_mmio_base = (uintptr_t)disk;
    disk[0x70 / 4] = 15;
    disk[0x50 / 4] = 7;
    int fine = rt_arm_virtio_blk_read_sector_direct(1) == 0xffffffffULL && disk[0x50 / 4] == 0;
    fine &= disk[0x70 / 4] == (15 | 128);
    uint16_t before = *asked;
    disk[0x50 / 4] = 7;
    fine &= rt_arm_virtio_blk_read_sector_direct(2) == 0xffffffffULL && disk[0x50 / 4] == 7 && *asked == before;
    say(fine, "a disk that did not answer in time is asked no more");

    /* A small file of the image on that disk. */
    g_arm_fat32_spc = 1;
    g_simpleos_blk_ready = 1;
    size_t kept = 0;
    fine = 1;
    for (int round = 0; round < 3; round++) {
        begin();
        g_svc_fds[9].used = 1;
        g_svc_fds[9].ram_index = -1;
        g_svc_fds[9].owner_root = program;
        g_svc_fds[9].cluster = 5;
        g_svc_fds[9].size = 100;
        call(31, 9, ROOM_VA, 8, -5); call(31, 9, ROOM_VA, 8, -5);
        fine &= run(0);
        if (!round) kept = _heap_state.live_bytes;
    }
    say(fine && _heap_state.live_bytes == kept, "a file that could not be loaded has no contents and keeps no memory");
    g_arm_virtio_blk_mmio_base = base;
}

void spl_start(void)
{
    program = rt_arm64_user_as_create();
    pages = program + ARM64_UAS_TABLE_BYTES;
    for (int i = 0; i < 4; i++) arm64_zero_page(pages + 4096ULL * i);
    __builtin_memcpy((void *)(uintptr_t)pages, user_begin, (size_t)((uintptr_t)user_end - (uintptr_t)user_begin));
    arm64_sync_icache_range(pages, 4096);
    calls = (Call *)(uintptr_t)(pages + 4096);
    room = (char *)(uintptr_t)(pages + 8192);
    int mapped = program && rt_arm64_user_as_map_page(program, 0x1000, pages, ARM64_VM_USER);
    for (uint64_t i = 1; mapped && i < 4; i++)
        mapped = (int)rt_arm64_user_as_map_page(program, CALLS_VA + 4096 * (i - 1), pages + 4096 * i,
                                                ARM64_VM_USER | ARM64_VM_WRITABLE | ARM64_VM_NO_EXECUTE);
    if (mapped) files();
    small_queue();
    slow_disk();
    serial_puts("FILES end\r\n");
    register uint64_t off __asm__("x0") = 0x84000008U; /* PSCI SYSTEM_OFF */
    __asm__ volatile("hvc #0" : "+r"(off) : : "memory");
}
