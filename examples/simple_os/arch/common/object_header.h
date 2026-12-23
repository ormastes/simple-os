/* Which heap values start with a HeapHeader. A pointer tag alone does not say
 * so: compiled code also tags plain structs, whose first word may hold any
 * number. On x86_64 the allocator knows the answer, so nobody reads the
 * contents to guess it. The mark sits in the block head in front of the data:
 * constant time, no memory. An address the allocator does not know has no
 * header. Include this after IS_HEAP and DECODE_PTR are declared. */
#pragma once
#include <stddef.h>

#if defined(__x86_64__) && !__STDC_HOSTED__
void *rt_object_alloc(size_t bytes);           /* for constructors that write a header */
int rt_object_has_header(const void *object);  /* any address may be asked about */
#define HAS_HEADER(v) \
    (((uint64_t)(v) & 7) == 1 && rt_object_has_header((const void *)((uint64_t)(v) & ~7ULL)))
#else /* No block heads: the bump heaps of the other architectures, and host tests
       * that compile kernel functions against the malloc of the host. The tag is
       * trusted there. */
#define HAS_HEADER(v) IS_HEAP(v)
#define rt_object_alloc(bytes) malloc(bytes)
#endif
#define OBJECT_OF(v)  (HAS_HEADER(v) ? (HeapHeader *)DECODE_PTR(v) : (HeapHeader *)0)
