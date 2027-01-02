/* Built and run by fat32_reserved_name_contract_test.shs. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "fat32_reserved_name.h"

/* One sector for each cluster; the root is cluster 2. */
static uint8_t disk[8][512];
static int reads, sick;      /* the read number `sick` of a walk fails */

/* ---- what the walker of x86_64 stands on ---- */
static struct { uint32_t sectors_per_cluster, root_cluster; } _fat32 = { 1, 2 };
static void *nvme_alloc_aligned(size_t size, size_t to) { (void)to; return malloc(size); }
static void nvme_free_aligned(void *p) { free(p); }
static int _fat32_read_cluster(uint32_t c, uint8_t *out) { memcpy(out, disk[c], 512); return ++reads == sick ? -1 : 0; }
static uint32_t _fat32_next_cluster(uint32_t c) { (void)c; return 0x0fffffffU; }
#include "x86_64.inc"

/* ---- what the walker of arm64 stands on ---- */
typedef uint64_t RuntimeValue;
static uint64_t g_arm_fat32_spc = 1;
static RuntimeValue rt_arm_fat32_probe_bpb_from_virtio(void) { return 1; }
static uint32_t _simpleos_rd16(const uint8_t *p) { return p[0] | (uint32_t)p[1] << 8; }
static uint32_t _simpleos_rd32(const uint8_t *p) { return _simpleos_rd16(p) | _simpleos_rd16(p + 2) << 16; }
static uint32_t _simpleos_fat_cluster_lba(uint32_t c) { return c; }
static int _simpleos_blk_read_sector(uint32_t lba, uint8_t *out) { memcpy(out, disk[lba], 512); return ++reads != sick; }
static uint32_t _simpleos_fat_next(uint32_t c) { (void)c; return 0x0fffffffU; }
#include "arm64.inc"

static uint8_t *put(uint8_t *at, const char *short_name, const char *long_name, int attr, int cluster)
{
    static const int places[13] = { 1, 3, 5, 7, 9, 14, 16, 18, 20, 22, 24, 28, 30 };
    if (long_name) {
        uint32_t sum = 0, n = (uint32_t)strlen(long_name);
        for (int i = 0; i < 11; i++) sum = (((sum & 1) << 7) + (sum >> 1) + (uint8_t)short_name[i]) & 0xff;
        memset(at, 0xff, 32);
        at[0] = 0x41; at[11] = 0x0f; at[12] = 0; at[13] = (uint8_t)sum; at[26] = at[27] = 0;
        for (uint32_t i = 0; i < 13 && i <= n; i++) {
            at[places[i]] = (uint8_t)(i < n ? long_name[i] : 0);
            at[places[i] + 1] = 0;
        }
        at += 32;
    }
    memset(at, 0, 32);
    memcpy(at, short_name, 11);
    at[11] = (uint8_t)attr;
    at[26] = (uint8_t)cluster;
    at[28] = 3;
    return at + 32;
}

static void write_disk(const char *sys, const char *sys_long, const char *secret, const char *secret_long)
{
    memset(disk, 0, sizeof(disk));
    put(put(disk[2], sys, sys_long, 0x10, 3), "A       TXT", 0, 0x20, 6);
    uint8_t *at = put(put(disk[3], ".          ", 0, 0x10, 3), "..         ", 0, 0x10, 0);
    put(put(at, secret, secret_long, 0x10, 4), "B       TXT", 0, 0x20, 6);
    at = put(put(disk[4], ".          ", 0, 0x10, 4), "..         ", 0, 0x10, 3);
    put(at, "KEY        ", 0, 0x20, 5);
}

static int asked, wrong;
static void ask(const char *path, int x86, int arm)
{
    asked++;
    uint32_t cluster = 0, size = 0;
    uint8_t attr = 0;
    reads = 0;
    int got_x86 = _fat32_find_path(path, &cluster, &size, &attr) == 0;
    reads = 0;
    int got_arm = _simpleos_resolve_path(path, (int64_t)strlen(path), &size, 0) >= 2;
    if (got_x86 == x86 && got_arm == arm) return;
    printf("WRONG %s: x86_64 %d (expected %d), arm64 %d (expected %d)\n", path, got_x86, x86, got_arm, arm);
    wrong++;
}

int main(void)
{
    /* x86_64 knows short names only, so "Quiet Place" is missing there anyway. */
    write_disk("SYS        ", 0, "SECRET     ", "Quiet Place");
    ask("/SYS/SECRET/KEY", 1, 1); ask("/sys/secret/KEY", 1, 1); ask("/SYS/B.TXT", 1, 1); ask("/A.TXT", 1, 1);
    ask("/SYS/Quiet Place/KEY", 0, 0); ask("/SYS/Quiet Place", 0, 0);
    write_disk("SYS        ", "Quiet Hall", "SECRET     ", 0);
    ask("/SYS/SECRET/KEY", 1, 1); ask("/Quiet Hall/SECRET/KEY", 0, 0); ask("/Quiet Hall/B.TXT", 0, 1);
    write_disk("HALL       ", "sys", "PLACE      ", "secret");
    ask("/HALL/PLACE/KEY", 0, 0); ask("/HALL/PLACE", 0, 0); ask("/HALL/B.TXT", 1, 1); ask("/A.TXT", 1, 1);
    ask("/sys/secret/KEY", 0, 1); ask("/sys/PLACE/KEY", 0, 0); ask("/HALL/secret/KEY", 0, 0);
    /* "." and ".." on the way: the walkers may find them or not, but not the tree. */
    ask("/HALL/./PLACE/KEY", 0, 0); ask("/HALL/PLACE/../PLACE/KEY", 0, 0); ask("/HALL/./././PLACE", 0, 0);
    write_disk("SYS        ", 0, "SECRET     ", "Quiet Place");
    ask("/SYS/./Quiet Place/KEY", 0, 0); ask("/SYS/SECRET/../Quiet Place/KEY", 0, 0);
    /* A second entry for the same folder, before or behind the real one. */
    for (int first = 0; first < 2; first++) {
        write_disk("SYS        ", 0, "SECRET     ", 0);
        put(put(put(disk[2], first ? "HALL       " : "SYS        ", 0, 0x10, 3), first ? "SYS        " : "HALL       ", 0, 0x10, 3),
            "A       TXT", 0, 0x20, 6);
        uint8_t *at = put(disk[3], first ? "PLACE      " : "SECRET     ", 0, 0x10, 4);
        put(put(at, first ? "SECRET     " : "PLACE      ", 0, 0x10, 4), "B       TXT", 0, 0x20, 6);
        ask("/SYS/SECRET/KEY", 1, 1); ask("/HALL/SECRET/KEY", 0, 0); ask("/HALL/PLACE/KEY", 0, 0);
        ask("/SYS/PLACE/KEY", 0, 0); ask("/HALL/B.TXT", 1, 1); ask("/A.TXT", 1, 1);
    }
    write_disk("PLACE      ", 0, "SECRET     ", 0);
    put(put(disk[2], "HALL       ", 0, 0x10, 3), "HOME       ", "sys", 0x10, 3);
    ask("/HALL/SECRET/KEY", 0, 0); ask("/HALL/B.TXT", 1, 1);
    /* The folder that would tell cannot be read. */
    write_disk("HALL       ", 0, "SECRET     ", 0);
    sick = 2; ask("/HALL", 0, 0); sick = 0; ask("/HALL", 1, 1);
    /* The same names elsewhere are ordinary. */
    write_disk("SYS        ", 0, "PLACE      ", "secrets");
    ask("/SYS/PLACE/KEY", 1, 1);
    write_disk("HOME       ", 0, "SECRET     ", "Quiet Place");
    ask("/HOME/SECRET/KEY", 1, 1); ask("/HOME/Quiet Place/KEY", 0, 1);
    if (!wrong) printf("PASS - %d paths, x86_64 and arm64\n", asked);
    return wrong != 0;
}
