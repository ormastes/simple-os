/* Integers read back out of tagged values by the shared x86_64 value registry. */
#include <stdio.h>
#include <stdlib.h>
#include "../baremetal_runtime.h"

#define SIMPLEOS_FV_ALLOC(size) malloc(size)
#define SIMPLEOS_FV_PANIC(message) abort()
#include "freestanding_value_registry_impl.h"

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
    return bad;
}
