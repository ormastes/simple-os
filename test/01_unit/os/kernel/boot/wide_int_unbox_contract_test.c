/* Integers read back out of tagged values by the shared x86_64 value registry,
 * and the byte functions of primitives.c that take such integers. */
#include <stdio.h>
#include <stdlib.h>
#include "../baremetal_runtime.h"

#define SIMPLEOS_FV_ALLOC(size) malloc(size)
#define SIMPLEOS_FV_PANIC(message) abort()
#include "freestanding_value_registry_impl.h"
#include "../../x86_64/boot/primitives.c"

/* The byte arrays that primitives.c builds arrive here. */
static uint8_t pushed[16];
static int count;
RuntimeValue rt_array_new(RuntimeValue capacity) { (void)capacity; count = 0; return NIL_VALUE; }
int8_t rt_array_push(RuntimeValue array, RuntimeValue value)
{
    (void)array;
    pushed[count++ & 15] = (uint8_t)DECODE_INT(value);
    return 1;
}
int64_t rt_rdrand(void) { return 0; }
RuntimeValue rt_string_from_cstr(const char *text) { (void)text; return NIL_VALUE; }
/* The rest of the registry and of primitives.c links these from other runtime
 * files. Nothing here may call them; a stand-in with an answer would hide it. */
RuntimeValue rt_value_int(RuntimeValue value) { (void)value; abort(); }
RuntimeValue rt_value_as_int(RuntimeValue value) { (void)value; abort(); }
RuntimeValue rt_value_is_int(RuntimeValue value) { (void)value; abort(); }

static int bad;
static void same(const char *what, int64_t got, int64_t want)
{
    if (got == want) return;
    fprintf(stderr, "%s: got %lld, want %lld\n", what, (long long)got, (long long)want);
    bad = 1;
}

int main(void)
{
    const int64_t top = ((int64_t)1 << 60) - 1;
    const int64_t numbers[] = { 0, 1, -1, 42, -42, top, -top - 1 };
    for (size_t i = 0; i < sizeof numbers / sizeof *numbers; i++) {
        same("DECODE_INT", DECODE_INT(ENCODE_INT(numbers[i])), numbers[i]);
        same("rt_value_unbox_int", rt_value_unbox_int(ENCODE_INT(numbers[i])), numbers[i]);
        same("rt_value_as_int_wide", rt_value_as_int_wide(ENCODE_INT(numbers[i])), numbers[i]);
    }
    const int64_t wide[] = { top + 1, -top - 2, INT64_MAX, INT64_MIN, -1 };
    for (size_t i = 0; i < sizeof wide / sizeof *wide; i++)
        same("boxed", rt_value_as_int_wide(rt_value_u64(wide[i])), wide[i]);
    same("nil", rt_value_as_int_wide(NIL_VALUE), 0);
    same("true", rt_value_as_int_wide(TAGGED_BOOL_TRUE), 1);
    same("false", rt_value_as_int_wide(TAGGED_BOOL_FALSE), 0);
    static union { HeapHeader header; uint64_t room[4]; } text;
    text.header.type = HEAP_STRING;
    same("a text stays a text", rt_value_as_int_wide(ENCODE_PTR(&text)), ENCODE_PTR(&text));

    const uint64_t big = 0xF123456789ABCDEFu;
    uint64_t back = 0;
    u64_to_bytes_be(rt_value_u64((int64_t)big));
    for (int i = 0; i < 8; i++) back = back << 8 | pushed[i];
    same("u64_to_bytes_be of a box", (int64_t)back, (int64_t)big);
    u64_to_bytes_le(rt_value_u64((int64_t)big));
    for (int i = 0; i < 8; i++) back = back << 8 | pushed[7 - i];
    same("u64_to_bytes_le of a box", (int64_t)back, (int64_t)big);

    /* An offset below 0 must not reach the bytes in front of the buffer. */
    static _Alignas(8) uint8_t room[32];
    for (int i = 0; i < 32; i++) room[i] = 7;
    const RuntimeValue buffer = ENCODE_PTR(room + 16), before = ENCODE_INT(-8);
    same("spl_read_u8 inside", spl_read_u8(buffer, ENCODE_INT(1)), ENCODE_INT(7));
    same("spl_read_u8 below", spl_read_u8(buffer, before), ENCODE_INT(0));
    same("spl_read_i32 below", spl_read_i32(buffer, before), ENCODE_INT(0));
    same("spl_read_ptr below", spl_read_ptr(buffer, before), NIL_VALUE);
    count = 0;
    spl_read_bytes(buffer, before, ENCODE_INT(2));
    same("spl_read_bytes below", count, 0);
    static union { RuntimeString text; uint8_t bytes[64]; } data;
    data.text.hdr.type = HEAP_STRING;
    data.text.len = 1;
    spl_write_u8(buffer, before, ENCODE_INT(9));
    spl_write_bytes(buffer, before, ENCODE_PTR(&data), ENCODE_INT(1));
    same("writes below", room[8], 7);
    spl_write_u8(buffer, ENCODE_INT(1), ENCODE_INT(9));
    spl_write_bytes(buffer, ENCODE_INT(2), ENCODE_PTR(&data), ENCODE_INT(1));
    same("spl_write_u8 inside", room[17], 9);
    same("spl_write_bytes inside", room[18], 0);
    return bad;
}
