#ifndef SIMPLEOS_FAT32_RESERVED_NAME_H
#define SIMPLEOS_FAT32_RESERVED_NAME_H

#include <stdint.h>

/* A FAT32 entry has a long and a short name that need not look alike. The rights
 * for /SYS/SECRET are checked on the text of a path, so a walk must not find that
 * folder by a name that does not show it. The Simple side of the same rule is
 * fat32_hidden_name in services/fat32/fat32_entry_facts.spl.
 *
 * Start a walk with { root cluster, 0, 0, lookup } and ask for every entry it found. */
#define FAT32_NAMED_UNREAD 0xffffffffU
typedef struct {
    uint32_t root;
    uint32_t sys;   /* first cluster of /SYS, once the walk went through it */
    int shown;      /* it was found by the name SYS */
    /* First cluster of the folder called `name` in `dir`: 0 when there is none,
     * FAT32_NAMED_UNREAD when that cannot be told. */
    uint32_t (*named)(uint32_t dir, const char *name);
} Fat32ReservedWalk;

static char fat32_reserved_upper(char c) { return c >= 'a' && c <= 'z' ? (char)(c - 32) : c; }

/* Is this entry called `name`, by its short name or by the long name in the slot
 * before it? `name` has at most 8 capital letters, so one slot holds it. */
static int fat32_reserved_called(const uint8_t *entry, const uint8_t *slot, const char *name)
{
    static const uint8_t at[13] = { 1, 3, 5, 7, 9, 14, 16, 18, 20, 22, 24, 28, 30 };
    uint32_t n = 0;
    int is_short = 1, is_long = slot && (slot[0] & 0x3fU) == 1U && slot[11] == 0x0fU;
    while (name[n]) n++;
    for (uint32_t i = 0; i < 11U; i++)
        if (fat32_reserved_upper((char)entry[i]) != (i < n ? name[i] : ' ')) is_short = 0;
    for (uint32_t i = 0; is_long && i <= n; i++)
        if (slot[at[i] + 1] != 0U || fat32_reserved_upper((char)slot[at[i]]) != name[i]) is_long = 0;
    return is_short || is_long;
}

static uint32_t fat32_reserved_cluster(const uint8_t *entry)
{
    return (uint32_t)entry[20] << 16 | (uint32_t)entry[21] << 24 | (uint32_t)entry[26] | (uint32_t)entry[27] << 8;
}

/* In the directory `dir`, the part `part` of a path found `entry`; `slot` is the
 * long-name slot right before it, or null. Compares folders, not the place in the
 * path, so "." and ".." change nothing. Returns 0 when the walk must answer as for
 * a missing name. */
static int fat32_reserved_step(Fat32ReservedWalk *walk, uint32_t dir, const uint8_t *entry, const uint8_t *slot,
                               const char *part, uint32_t len)
{
    int in_root = dir == walk->root;
    if (!in_root && (!walk->sys || dir != walk->sys)) return 1;
    const char *name = in_root ? "SYS" : "SECRET";
    if ((entry[11] & 0x10U) == 0) return 1;
    uint32_t cluster = fat32_reserved_cluster(entry);
    if (!fat32_reserved_called(entry, slot, name)) {
        /* Two entries can lead to one folder. */
        uint32_t real = walk->named(dir, name);
        if (real == FAT32_NAMED_UNREAD) return 0;
        if (real == 0U || real != cluster) return 1;
    }
    uint32_t i = 0;
    while (i < len && name[i] && fat32_reserved_upper(part[i]) == name[i]) i++;
    int shown = i == len && !name[i];
    if (!in_root) return walk->shown && shown;
    walk->sys = cluster;
    walk->shown = shown;
    return 1;
}

#endif
