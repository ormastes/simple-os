#include <stdint.h>

#define O_RDONLY   0x0000
#define O_WRONLY   0x0001
#define O_RDWR     0x0002
#define O_CREAT    0x0040
#define O_EXCL     0x0080
#define O_TRUNC    0x0200
#define O_APPEND   0x0400

#define F_GETFD    1
#define F_SETFD    2
#define F_GETFL    3
#define F_SETFL    4
#define F_SIMPLEOS_GET_OFD 0x534F0001u

struct simple_stat {
    uint8_t pad0[16];
    uint32_t st_mode;
    uint8_t pad1[28];
    uint64_t st_size;
    uint8_t pad2[40];
};

static inline int64_t sc6(uint64_t n, uint64_t a0, uint64_t a1, uint64_t a2,
                          uint64_t a3, uint64_t a4, uint64_t a5) {
    int64_t ret;
    register uint64_t r10 __asm__("r10") = a3;
    register uint64_t r8 __asm__("r8") = a4;
    register uint64_t r9 __asm__("r9") = a5;
    __asm__ __volatile__(
        "syscall"
        : "=a"(ret), "+D"(a0), "+S"(a1), "+d"(a2), "+r"(r10), "+r"(r8), "+r"(r9)
        : "a"(n)
        : "rcx", "r11", "memory");
    return ret;
}

static uint64_t slen(const char *s) {
    uint64_t n = 0;
    while (s[n]) n++;
    return n;
}

static void puts_com(const char *s) {
    while (*s) {
        sc6(60, (uint64_t)(uint8_t)*s++, 0, 0, 0, 0, 0);
    }
}

static void put_dec(int64_t v) {
    char buf[32];
    int i = 0;
    uint64_t u;
    if (v < 0) {
        sc6(60, '-', 0, 0, 0, 0, 0);
        u = (uint64_t)(-(v + 1)) + 1u;
    } else {
        u = (uint64_t)v;
    }
    if (u == 0) {
        sc6(60, '0', 0, 0, 0, 0, 0);
        return;
    }
    while (u > 0) {
        buf[i++] = (char)('0' + (u % 10u));
        u /= 10u;
    }
    while (i > 0) {
        sc6(60, (uint64_t)(uint8_t)buf[--i], 0, 0, 0, 0, 0);
    }
}

static int g_bad = 0;

static void check(int cond, const char *name, int64_t got, int64_t want) {
    if (cond) {
        puts_com("[lcalls] ok ");
        puts_com(name);
        puts_com("\r\n");
    } else {
        puts_com("[lcalls] BAD ");
        puts_com(name);
        puts_com(" got=");
        put_dec(got);
        puts_com(" want=");
        put_dec(want);
        puts_com("\r\n");
        g_bad++;
    }
}

static int64_t sys_open(const char *p, uint64_t flags) {
    return sc6(30, (uint64_t)(uintptr_t)p, slen(p), flags, 0644, 0, 0);
}
static int64_t sys_read(int64_t fd, void *buf, uint64_t n) {
    return sc6(31, (uint64_t)fd, (uint64_t)(uintptr_t)buf, n, 0, 0, 0);
}
static int64_t sys_write(int64_t fd, const void *buf, uint64_t n) {
    return sc6(32, (uint64_t)fd, (uint64_t)(uintptr_t)buf, n, 0, 0, 0);
}
static int64_t sys_close(int64_t fd) {
    return sc6(33, (uint64_t)fd, 0, 0, 0, 0, 0);
}
static int64_t sys_stat(const char *p, struct simple_stat *st) {
    return sc6(34, (uint64_t)(uintptr_t)p, slen(p), (uint64_t)(uintptr_t)st, 0, 0, 0);
}
static int64_t sys_fstat(int64_t fd, struct simple_stat *st) {
    return sc6(34, (uint64_t)fd, 0, (uint64_t)(uintptr_t)st, 1, 0, 0);
}
static int64_t sys_unlink(const char *p) {
    return sc6(39, (uint64_t)(uintptr_t)p, slen(p), 0, 0, 0, 0);
}
static int64_t sys_ftruncate(int64_t fd, int64_t len) {
    return sc6(43, (uint64_t)fd, (uint64_t)len, 0, 0, 0, 0);
}
static int64_t sys_rename(const char *o, const char *n) {
    return sc6(44, (uint64_t)(uintptr_t)o, slen(o),
               (uint64_t)(uintptr_t)n, slen(n), 0, 0);
}
static int64_t sys_lseek(int64_t fd, int64_t off, int64_t whence) {
    return sc6(46, (uint64_t)fd, (uint64_t)off, (uint64_t)whence, 0, 0, 0);
}
static int64_t sys_fcntl(int64_t fd, uint64_t cmd, uint64_t arg) {
    return sc6(69, (uint64_t)fd, cmd, arg, 0, 0, 0);
}
static int64_t sys_mmap(uint64_t len) {
    return sc6(10, 0, len, 3, 0x22, (uint64_t)-1, 0);
}
static int64_t sys_munmap(uint64_t addr, uint64_t len) {
    return sc6(11, addr, len, 0, 0, 0, 0);
}
static int64_t sys_mprotect(uint64_t addr, uint64_t len, uint64_t prot) {
    return sc6(12, addr, len, prot, 0, 0, 0);
}

static int eq_bytes(const char *a, const char *b, int n) {
    for (int i = 0; i < n; i++) {
        if (a[i] != b[i]) return 0;
    }
    return 1;
}

void _start(void) {
    struct simple_stat st;
    int64_t r;

    /* 1. unlink missing */
    r = sys_unlink("/NOPE.TMP");
    check(r == -2, "1-unlink-missing", r, -2);

    /* 2. unlink disk file refused and preserved */
    r = sys_unlink("/DISK.TXT");
    int64_t st_r = sys_stat("/DISK.TXT", &st);
    check(r == -30 && st_r == 0 && st.st_size == 9, "2-unlink-disk-erofs",
          (r == -30) ? (int64_t)st.st_size : r, -30);

    /* 3. rename missing */
    r = sys_rename("/NOPE.TMP", "/DEST.TMP");
    check(r == -2, "3-rename-missing", r, -2);

    /* 4. rename disk file refused */
    r = sys_rename("/DISK.TXT", "/MOVED.TXT");
    check(r == -30, "4-rename-disk-erofs", r, -30);

    /* 5. ftruncate invalid and stdio fds */
    int64_t r1 = sys_ftruncate(99, 4);
    int64_t r2 = sys_ftruncate(1, 4);
    check(r1 == -9 && r2 == -9, "5-ftruncate-ebadf", r1 != -9 ? r1 : r2, -9);

    /* 6. ftruncate disk file refused */
    int64_t dfd = sys_open("/DISK.TXT", O_RDONLY);
    int64_t fr = (dfd >= 3) ? sys_ftruncate(dfd, 2) : dfd;
    int64_t cr = (dfd >= 3) ? sys_close(dfd) : -1;
    check(dfd >= 3 && fr == -30 && cr == 0, "6-ftruncate-disk-erofs", fr, -30);

    /* 7. full RAM output lifecycle */
    int ok7 = 1;
    int64_t bad7 = 0;
    int64_t fd = sys_open("/TMP1.OUT", O_CREAT | O_RDWR);
    if (fd < 3) { ok7 = 0; bad7 = fd; }
    if (ok7 && sys_write(fd, "ABCDEFGH", 8) != 8) { ok7 = 0; bad7 = 101; }
    if (ok7 && sys_ftruncate(fd, 3) != 0) { ok7 = 0; bad7 = 102; }
    if (ok7 && (sys_fstat(fd, &st) != 0 || st.st_size != 3)) { ok7 = 0; bad7 = 103; }
    if (ok7 && (sys_stat("/TMP1.OUT", &st) != 0 || st.st_size != 3)) { ok7 = 0; bad7 = 104; }
    if (ok7 && sys_ftruncate(fd, 6) != 0) { ok7 = 0; bad7 = 105; }
    char buf[8];
    if (ok7 && sys_lseek(fd, 0, 0) != 0) { ok7 = 0; bad7 = 106; }
    if (ok7 && (sys_read(fd, buf, 6) != 6 || !eq_bytes(buf, "ABC\0\0\0", 6))) { ok7 = 0; bad7 = 107; }
    if (ok7 && sys_ftruncate(fd, -1) != -22) { ok7 = 0; bad7 = 108; }
    if (ok7 && sys_ftruncate(fd, 10L << 20) != -27) { ok7 = 0; bad7 = 109; }
    if (ok7 && sys_close(fd) != 0) { ok7 = 0; bad7 = 110; }
    if (ok7 && sys_ftruncate(fd, 1) != -9) { ok7 = 0; bad7 = 111; }
    if (ok7 && sys_rename("/TMP1.OUT", "/FINAL.OUT") != 0) { ok7 = 0; bad7 = 112; }
    if (ok7 && sys_stat("/TMP1.OUT", &st) != -2) { ok7 = 0; bad7 = 113; }
    if (ok7 && (sys_stat("/FINAL.OUT", &st) != 0 || st.st_size != 6)) { ok7 = 0; bad7 = 114; }
    if (ok7 && sys_unlink("/FINAL.OUT") != 0) { ok7 = 0; bad7 = 115; }
    if (ok7 && sys_stat("/FINAL.OUT", &st) != -2) { ok7 = 0; bad7 = 116; }
    if (ok7 && sys_unlink("/FINAL.OUT") != -2) { ok7 = 0; bad7 = 117; }
    int64_t afd = ok7 ? sys_open("/AFTER.OUT", O_CREAT | O_RDWR) : -1;
    if (ok7 && afd < 3) { ok7 = 0; bad7 = 118; }
    if (ok7 && sys_write(afd, "OK", 2) != 2) { ok7 = 0; bad7 = 119; }
    if (ok7 && sys_unlink("/AFTER.OUT") != 0) { ok7 = 0; bad7 = 120; }
    if (ok7 && sys_stat("/AFTER.OUT", &st) != -2) { ok7 = 0; bad7 = 121; }
    if (ok7 && sys_close(afd) != 0) { ok7 = 0; bad7 = 122; }
    int64_t afd2 = ok7 ? sys_open("/AFTER2.OUT", O_CREAT | O_RDWR) : -1;
    if (ok7 && afd2 < 3) { ok7 = 0; bad7 = 123; }
    if (ok7 && sys_close(afd2) != 0) { ok7 = 0; bad7 = 124; }
    if (ok7 && sys_unlink("/AFTER2.OUT") != 0) { ok7 = 0; bad7 = 125; }
    check(ok7, "7-ram-output-lifecycle", bad7, 0);

    /* 8. clang/lld temp-file placeholder workflow */
    int ok8 = 1;
    int64_t bad8 = 0;
    int64_t tfd = sys_open("/OUT.TMP", O_CREAT | O_WRONLY);
    int64_t ofd = (tfd >= 3) ? sys_open("/OUT.O", O_CREAT | O_WRONLY) : -1;
    if (tfd < 3 || ofd < 3) { ok8 = 0; bad8 = 201; }
    if (ok8 && sys_ftruncate(ofd, 4) != 0) { ok8 = 0; bad8 = 202; }
    if (ok8 && sys_write(ofd, "ELF!", 4) != 4) { ok8 = 0; bad8 = 203; }
    if (ok8 && sys_close(ofd) != 0) { ok8 = 0; bad8 = 204; }
    if (ok8 && sys_rename("/OUT.O", "/HELLO.ELF") != 0) { ok8 = 0; bad8 = 205; }
    if (ok8 && (sys_stat("/HELLO.ELF", &st) != 0 || st.st_size != 4)) { ok8 = 0; bad8 = 206; }
    if (ok8 && sys_unlink("/HELLO.ELF") != 0) { ok8 = 0; bad8 = 207; }
    check(ok8, "8-lld-temp-workflow", bad8, 0);

    /* 9. mprotect returns -EOPNOTSUPP */
    int64_t p1 = sys_mmap(4096);
    int64_t mp = (p1 > 0) ? sys_mprotect((uint64_t)p1, 4096, 1) : p1;
    check(p1 > 0 && mp == -95, "9-mprotect-eopnotsupp", mp, -95);

    /* 10. munmap validation, LIFO zeroing reclaim, non-LIFO accept */
    int ok10 = 1;
    int64_t bad10 = 0;
    if (sys_munmap(0, 0) != -22) { ok10 = 0; bad10 = 301; }
    if (ok10 && sys_munmap((uint64_t)p1 + 1u, 4096) != -22) { ok10 = 0; bad10 = 302; }
    if (ok10) {
        *(volatile uint8_t *)(uintptr_t)p1 = 0x5Au;
        if (sys_munmap((uint64_t)p1, 4096) != 0) { ok10 = 0; bad10 = 303; }
    }
    int64_t p2 = ok10 ? sys_mmap(4096) : 0;
    if (ok10 && (p2 != p1 || *(volatile uint8_t *)(uintptr_t)p2 != 0u)) { ok10 = 0; bad10 = 304; }
    int64_t p3 = ok10 ? sys_mmap(4096) : 0;
    int64_t p4 = ok10 ? sys_mmap(4096) : 0;
    if (ok10 && (p3 <= 0 || p4 <= 0 || sys_munmap((uint64_t)p3, 4096) != 0)) { ok10 = 0; bad10 = 305; }
    check(ok10, "10-munmap-lifo-and-bounds", bad10, 0);

    /* 11. fcntl real state + O_APPEND */
    int ok11 = 1;
    int64_t bad11 = 0;
    if (sys_fcntl(99, F_GETFL, 0) != -9) { ok11 = 0; bad11 = 401; }
    int64_t ffd = ok11 ? sys_open("/FC.OUT", O_CREAT | O_RDWR) : -1;
    if (ok11 && ffd < 3) { ok11 = 0; bad11 = 402; }
    if (ok11 && sys_fcntl(ffd, F_GETFD, 0) != 0) { ok11 = 0; bad11 = 403; }
    if (ok11 && sys_fcntl(ffd, F_SETFD, 1) != 0) { ok11 = 0; bad11 = 404; }
    if (ok11 && sys_fcntl(ffd, F_GETFD, 0) != 1) { ok11 = 0; bad11 = 405; }
    if (ok11 && sys_fcntl(ffd, F_GETFL, 0) != 2) { ok11 = 0; bad11 = 406; }
    if (ok11 && sys_fcntl(ffd, F_SETFL, O_APPEND) != 0) { ok11 = 0; bad11 = 407; }
    if (ok11 && sys_fcntl(ffd, F_GETFL, 0) != (O_RDWR | O_APPEND)) { ok11 = 0; bad11 = 408; }
    if (ok11 && sys_write(ffd, "AB", 2) != 2) { ok11 = 0; bad11 = 409; }
    if (ok11 && sys_lseek(ffd, 0, 0) != 0) { ok11 = 0; bad11 = 410; }
    if (ok11 && sys_write(ffd, "CD", 2) != 2) { ok11 = 0; bad11 = 411; }
    if (ok11 && (sys_fstat(ffd, &st) != 0 || st.st_size != 4)) { ok11 = 0; bad11 = 412; }
    if (ok11 && sys_lseek(ffd, 0, 0) != 0) { ok11 = 0; bad11 = 413; }
    if (ok11 && (sys_read(ffd, buf, 4) != 4 || !eq_bytes(buf, "ABCD", 4))) { ok11 = 0; bad11 = 414; }
    if (ok11 && sys_fcntl(ffd, F_SIMPLEOS_GET_OFD, 0) != ffd) { ok11 = 0; bad11 = 415; }
    if (ok11 && sys_fcntl(ffd, 9999, 0) != -22) { ok11 = 0; bad11 = 416; }
    if (ok11 && sys_close(ffd) != 0) { ok11 = 0; bad11 = 417; }
    if (ok11 && sys_unlink("/FC.OUT") != 0) { ok11 = 0; bad11 = 418; }
    check(ok11, "11-fcntl-and-append", bad11, 0);

    sc6(0, (uint64_t)g_bad, 0, 0, 0, 0, 0);
    for (;;) __asm__ __volatile__("ud2");
}
