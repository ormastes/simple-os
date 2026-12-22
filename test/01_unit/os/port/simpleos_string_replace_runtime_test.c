/* Runs arch/common/boot/baremetal_text_replace.h on the host. TEXT_LEN is the
 * type of RuntimeString.len: uint32_t on x86_32 and arm32, uint64_t elsewhere. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef int64_t RuntimeValue;
typedef struct { uint32_t type, size; } HeapHeader;
typedef struct { HeapHeader hdr; TEXT_LEN len; char data[]; } RuntimeString;
#define HEAP_STRING 1
#define NIL ((RuntimeValue)3)
#define IS_HEAP(v) (((v) & 7) == 1)
#define ENCODE_PTR(p) ((RuntimeValue)(uintptr_t)(p) | 1)
#define DECODE_PTR(v) ((void *)((uintptr_t)(v) & ~(uintptr_t)7))

static size_t allocated;
static void *test_alloc(size_t size) { allocated = size; return malloc(size); }
#define TEXT_REPLACE_ALLOC(size) test_alloc(size)
#define TEXT_REPLACE_MAX 64u
#include "../../../../examples/simple_os/arch/common/boot/baremetal_text_replace.h"

static RuntimeValue text(const char *chars)
{
    size_t len = strlen(chars);
    RuntimeString *t = malloc(sizeof(RuntimeString) + len + 1);
    t->hdr.type = HEAP_STRING;
    t->hdr.size = 0;
    t->len = (TEXT_LEN)len;
    memcpy(t->data, chars, len + 1);
    return ENCODE_PTR(t);
}

static int failures;
static void check(int ok, const char *what)
{
    if (!ok) { printf("FAIL %s\n", what); failures++; }
}

static void expect_text(const char *in, const char *old, const char *with, const char *want)
{
    RuntimeString *r = DECODE_PTR(rt_string_replace(text(in), text(old), text(with)));
    check(r->hdr.type == HEAP_STRING && r->len == strlen(want) && strcmp(r->data, want) == 0, want);
}

const char *__asan_default_options(void) { return "detect_leaks=0"; }

int main(void)
{
    expect_text("aXaXc", "X", "-", "a-a-c");
    expect_text("aaa", "a", "bb", "bbbbbb");
    expect_text("abcabc", "b", "", "acac");
    expect_text("aaa", "aa", "b", "ba");
    expect_text("aba", "a", "aba", "abababa");
    expect_text("ab", "ab", "", "");
    expect_text("xab", "ab", "cd", "xcd");

    RuntimeValue in = text("xyz"), a = text("a"), empty = text("");
    check(rt_string_replace(in, a, a) == in, "no match returns the input");
    check(rt_string_replace(in, empty, a) == in, "empty needle returns the input");
    check(rt_string_replace(in, text("xyzw"), a) == in, "long needle returns the input");
    check(rt_string_replace(in, NIL, a) == in, "nil needle returns the input");
    check(rt_string_replace(NIL, a, a) == NIL, "nil input stays nil");
    check(rt_string_replace(empty, a, a) == empty, "empty input returns the input");
    RuntimeString *cut = DECODE_PTR(rt_string_replace(in, text("y"), NIL));
    check(cut->len == 2 && strcmp(cut->data, "xz") == 0, "nil replacement is empty");
    check(rt_string_replace_all(in, a, a) == in, "replace_all is the same function");

    /* 8 * 8 is the limit exactly, one more character is over it. */
    RuntimeString *full = DECODE_PTR(rt_string_replace(text("aaaaaaaa"), a, text("12345678")));
    check(full->len == 64 && allocated == sizeof(RuntimeString) + 65, "result at the limit");
    RuntimeValue over = text("aaaaaaaab");
    check(rt_string_replace(over, a, text("12345678")) == over, "result over the limit");
    return failures ? 1 : 0;
}
