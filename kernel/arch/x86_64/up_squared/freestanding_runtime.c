/* Freestanding allocation provider for the UP Squared ring-0 kernel.
 *
 * The x86_64 SimpleOS sysroot also contains a userspace malloc whose
 * growth path enters the kernel through `syscall`.  A kernel image cannot use
 * that ABI before (or after) entering ring 0.  Keep allocation inside the
 * linker-owned heap and make this object the malloc owner selected by the
 * Simple core archive.
 */
#include <stddef.h>
#include <stdint.h>
#include "../../../../../runtime/runtime_utf8_well_formed.h"

extern uint8_t rt_port_inb(uint16_t port);
extern void rt_port_outb(uint16_t port, uint8_t value);

static void up2_write_serial_byte(uint8_t byte) {
    while ((rt_port_inb((uint16_t)0x3fdu) & 0x20u) == 0u) { }
    rt_port_outb((uint16_t)0x3f8u, byte);
}

/* Retained C ABI required by the freestanding Simple core. Serial policy,
 * initialization, println, and readline remain owned by Pure Simple. */
long write(int descriptor, const void *buffer, size_t count) {
    if ((descriptor != 1 && descriptor != 2) || buffer == (const void *)0) {
        return -1;
    }
    const uint8_t *bytes = (const uint8_t *)buffer;
    for (size_t index = 0u; index < count; ++index) {
        up2_write_serial_byte(bytes[index]);
    }
    return (long)count;
}

extern unsigned char __heap_start[];
extern unsigned char __heap_end[];

typedef struct Up2HeapHeader {
    uint64_t size;
} Up2HeapHeader;

static uintptr_t up2_heap_next;

void *memcpy(void *destination, const void *source, size_t count) {
    unsigned char *out = (unsigned char *)destination;
    const unsigned char *in = (const unsigned char *)source;
    for (size_t index = 0u; index < count; ++index) {
        out[index] = in[index];
    }
    return destination;
}

void *memset(void *destination, int value, size_t count) {
    unsigned char *out = (unsigned char *)destination;
    for (size_t index = 0u; index < count; ++index) {
        out[index] = (unsigned char)value;
    }
    return destination;
}

int memcmp(const void *left, const void *right, size_t count) {
    const unsigned char *a = (const unsigned char *)left;
    const unsigned char *b = (const unsigned char *)right;
    for (size_t index = 0u; index < count; ++index) {
        if (a[index] != b[index]) {
            return a[index] < b[index] ? -1 : 1;
        }
    }
    return 0;
}

size_t strlen(const char *text) {
    size_t length = 0u;
    while (text[length] != '\0') {
        ++length;
    }
    return length;
}

static int up2_align16(size_t value, size_t *aligned) {
    if (value > SIZE_MAX - 15u) {
        return 0;
    }
    *aligned = (value + 15u) & ~(size_t)15u;
    return 1;
}

void *malloc(size_t size) {
    size_t payload;
    if (size == 0u) {
        size = 1u;
    }
    if (!up2_align16(size, &payload)) {
        return (void *)0;
    }

    uintptr_t start = (uintptr_t)__heap_start;
    uintptr_t limit = (uintptr_t)__heap_end;
    uintptr_t next = up2_heap_next == 0u ? start : up2_heap_next;
    if (next < start || next > limit ||
        payload > (size_t)(limit - next) ||
        sizeof(Up2HeapHeader) > (size_t)(limit - next) - payload) {
        return (void *)0;
    }

    Up2HeapHeader *header = (Up2HeapHeader *)next;
    header->size = (uint64_t)payload;
    up2_heap_next = next + sizeof(*header) + payload;
    return (void *)(header + 1);
}

void free(void *pointer) {
    (void)pointer;
}

void *calloc(size_t count, size_t size) {
    if (size != 0u && count > SIZE_MAX / size) {
        return (void *)0;
    }
    size_t total = count * size;
    unsigned char *result = (unsigned char *)malloc(total);
    if (result == (void *)0) {
        return (void *)0;
    }
    memset(result, 0, total);
    return result;
}

void *realloc(void *pointer, size_t size) {
    if (pointer == (void *)0) {
        return malloc(size);
    }
    if (size == 0u) {
        return (void *)0;
    }

    Up2HeapHeader *old_header = ((Up2HeapHeader *)pointer) - 1;
    size_t old_size = (size_t)old_header->size;
    unsigned char *result = (unsigned char *)malloc(size);
    if (result == (void *)0) {
        return (void *)0;
    }
    size_t copy_size = old_size < size ? old_size : size;
    memcpy(result, pointer, copy_size);
    return result;
}

/* Minimal ring-0 providers required by the shared NVMe/storage closure. */
/* This board has no calibrated time source yet: no time. Only for the link of
 * the shared clock, which boot_monotonic_no_clock() keeps from being read. */
long gettimeofday(void *time, void *zone) {
    (void)time;
    (void)zone;
    return -1;
}

int64_t syscall(uint64_t id, uint64_t arg0, uint64_t arg1, uint64_t arg2,
                uint64_t arg3, uint64_t arg4) {
    (void)id; (void)arg0; (void)arg1; (void)arg2; (void)arg3; (void)arg4;
    return -38;
}


static inline int64_t up2_vread(int64_t address, int width) {
    uintptr_t p = (uintptr_t)address;
    if (width == 1) return *(volatile uint8_t *)p;
    if (width == 4) return *(volatile uint32_t *)p;
    return (int64_t)*(volatile uint64_t *)p;
}
static inline void up2_vwrite(int64_t address, int64_t value, int width) {
    uintptr_t p = (uintptr_t)address;
    if (width == 1) *(volatile uint8_t *)p = (uint8_t)value;
    else if (width == 4) *(volatile uint32_t *)p = (uint32_t)value;
    else *(volatile uint64_t *)p = (uint64_t)value;
}

uint8_t rt_volatile_read_u8(int64_t address) { return (uint8_t)up2_vread(address, 1); }
uint32_t rt_volatile_read_u32(int64_t address) { return (uint32_t)up2_vread(address, 4); }
uint64_t rt_volatile_read_u64(int64_t address) { return (uint64_t)up2_vread(address, 8); }
void rt_volatile_write_u8(int64_t address, int64_t value) { up2_vwrite(address, value, 1); }
void rt_volatile_write_u32(int64_t address, int64_t value) { up2_vwrite(address, value, 4); }
void rt_volatile_write_u64(int64_t address, int64_t value) { up2_vwrite(address, value, 8); }

int64_t rt_text_slice_audit_note_range(int64_t source, int64_t source_length,
                                       int64_t begin, int64_t finish) {
    (void)source; (void)source_length; (void)begin; (void)finish;
    return 0;
}

extern int64_t rt_array_len_safe(int64_t value);
extern int64_t rt_array_data_ptr(int64_t value);
extern int64_t rt_string_new(int64_t bytes, int64_t length);

/* Strict like the hosted runtime: ill-formed UTF-8 yields nil (3). */
int64_t rt_bytes_to_text(int64_t value) {
    int64_t length = rt_array_len_safe(value);
    int64_t data;
    if (value == 0 || length <= 0) {
        return rt_string_new(0, 0);
    }
    data = rt_array_data_ptr(value);
    if (!spl_utf8_well_formed((const uint8_t *)(uintptr_t)data, (size_t)length)) {
        return 3; /* RT_NIL, == SPL_UTF8_TEXT_REJECTED */
    }
    return rt_string_new(data, length);
}

long long strtoll(const char *text, char **end, int base) {
    const char *cursor = text;
    long long sign = 1;
    unsigned long long value = 0;
    if (base != 0 && base != 10) {
        if (end != (char **)0) *end = (char *)text;
        return 0;
    }
    while (*cursor == ' ' || *cursor == '\t' || *cursor == '\r' || *cursor == '\n') cursor++;
    if (*cursor == '-' || *cursor == '+') {
        if (*cursor == '-') sign = -1;
        cursor++;
    }
    while (*cursor >= '0' && *cursor <= '9') {
        value = value * 10u + (unsigned long long)(*cursor - '0');
        cursor++;
    }
    if (end != (char **)0) *end = (char *)cursor;
    return sign < 0 ? -(long long)value : (long long)value;
}
