/* Host self-test for zero-alloc identity fast paths in x86_64 rt_string_concat. */
#include <stdint.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef uint64_t RuntimeValue;
#define TAG_MASK 0x7ULL
#define HEAP_STRING 1
#define NIL_VALUE 0
#define IS_HEAP(v) (((v) & TAG_MASK) == 0 && (v) != 0)
#define DECODE_PTR(v) ((void *)(uintptr_t)(v))
#define ENCODE_PTR(p) ((RuntimeValue)(uintptr_t)(p))

typedef struct { uint32_t type; uint32_t size; } RuntimeHeader;
typedef struct { RuntimeHeader hdr; uint32_t len; char data[]; } RuntimeString;

static size_t g_alloc_count = 0;
static RuntimeString *mk_str(const char *s) {
    uint32_t n = (uint32_t)strlen(s);
    RuntimeString *r = (RuntimeString *)malloc(sizeof(RuntimeString) + n + 1);
    r->hdr.type = HEAP_STRING;
    r->hdr.size = (uint32_t)(sizeof(RuntimeString) + n + 1);
    r->len = n;
    memcpy(r->data, s, n);
    r->data[n] = '\0';
    return r;
}
static RuntimeValue test_concat(RuntimeValue a, RuntimeValue b) {
    if (!IS_HEAP(a) && !IS_HEAP(b)) return NIL_VALUE;
    RuntimeString *sa = IS_HEAP(a) ? (RuntimeString *)DECODE_PTR(a) : NULL;
    RuntimeString *sb = IS_HEAP(b) ? (RuntimeString *)DECODE_PTR(b) : NULL;
    uint32_t la = sa ? sa->len : 0;
    uint32_t lb = sb ? sb->len : 0;
    if (la == 0 && sb) return b;
    if (lb == 0 && sa) return a;
    g_alloc_count++;
    uint32_t total = la + lb;
    RuntimeString *r = (RuntimeString *)malloc(sizeof(RuntimeString) + total + 1);
    r->hdr.type = HEAP_STRING;
    r->hdr.size = (uint32_t)(sizeof(RuntimeString) + total + 1);
    r->len = total;
    if (sa) memcpy(r->data, sa->data, la);
    if (sb) memcpy(r->data + la, sb->data, lb);
    r->data[total] = '\0';
    return ENCODE_PTR(r);
}

int main(void) {
    RuntimeValue empty = ENCODE_PTR(mk_str(""));
    RuntimeValue hello = ENCODE_PTR(mk_str("hello"));
    RuntimeValue world = ENCODE_PTR(mk_str("world"));
    if (test_concat(empty, hello) != hello || g_alloc_count != 0) return 1;
    if (test_concat(hello, empty) != hello || g_alloc_count != 0) return 2;
    if (test_concat(empty, empty) != empty || g_alloc_count != 0) return 3;
    RuntimeValue hw = test_concat(hello, world);
    if (g_alloc_count != 1) return 4;
    RuntimeString *shw = (RuntimeString *)DECODE_PTR(hw);
    if (shw->len != 10 || strcmp(shw->data, "helloworld") != 0) return 5;
    printf("PASS rt_string_concat_empty_fastpath_test (allocs=%zu)\n", g_alloc_count);
    return 0;
}
