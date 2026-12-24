/* Harness for baremetal_rt_string_literal_intern_contract_test.shs. The
 * constructors above this point are the real boot definitions. */
static size_t test_heap_used;

static void *test_malloc(size_t n)
{
    size_t need = (n + 15u) & ~(size_t)15u;
    if (need > sizeof(_heap) - test_heap_used) return NULL;
    void *p = _heap + test_heap_used;
    test_heap_used += need;
    return p;
}

static int failures;
static void check(int ok, const char *what)
{
    if (!ok) { printf("FAIL %s\n", what); failures++; }
}

static RuntimeValue lit(const char *s, size_t n)
{
    return rt_string_new_literal((RuntimeValue)(uintptr_t)s, (RuntimeValue)n);
}

static int text_is(RuntimeValue v, const char *s, size_t n)
{
    if (!_is_heap_string_val(v)) return 0;
    RuntimeString *t = (RuntimeString *)DECODE_PTR(v);
    return t->len == n && memcmp(t->data, s, n) == 0 && t->data[n] == '\0';
}

static char many[6000][8];

int main(void)
{
    static const char hello[] = "hello world";
    static char buf[] = "abcd";

    /* Empty text: every constructor, any number of times, one allocation. */
    RuntimeValue e = rt_string_new(0, 0);
    size_t used = test_heap_used;
    int same = 1;
    for (int i = 0; i < 1000; i++)
        same &= rt_string_new(0, 0) == e && lit("", 0) == e && rt_string_from_cstr("") == e;
    check(same, "empty text is one shared object");
    check(test_heap_used == used, "repeated empty text does not grow the heap");
    check(text_is(e, "", 0), "empty text is classified as a kernel heap text");

    /* Literal: repeated evaluation of one site. */
    RuntimeValue h = lit(hello, 11);
    used = test_heap_used;
    same = 1;
    for (int i = 0; i < 1000; i++) same &= lit(hello, 11) == h;
    check(same && test_heap_used == used, "repeated literal does not grow the heap");
    check(text_is(h, "hello world", 11), "literal content");
    check(text_is(lit(hello, 5), "hello", 5), "same address, shorter length is another text");
    check(text_is(lit(hello + 6, 5), "world", 5), "shared tail is another text");

    /* Concatenation reads shared operands and must leave them unchanged. */
    check(text_is(rt_string_concat(e, h), "hello world", 11), "concat empty + literal");
    check(text_is(rt_string_concat(h, h), "hello worldhello world", 22), "concat literal + literal");
    check(text_is(e, "", 0) && text_is(h, "hello world", 11), "concat leaves operands unchanged");

    /* Bytes that change behind one address must never return the old text. */
    check(text_is(lit(buf, 4), "abcd", 4), "buffer first content");
    buf[1] = 'X';
    check(text_is(lit(buf, 4), "aXcd", 4), "buffer changed content");

    /* rt_string_new copies: runtime-built text keeps its own object. */
    check(rt_string_new((RuntimeValue)(uintptr_t)hello, 11) != h, "rt_string_new is not interned");

    /* More sites than the default cache holds stay correct. */
    int all = 1;
    for (int round = 0; round < 2; round++) {
        used = test_heap_used;
        for (int i = 0; i < 6000; i++) {
            if (round == 0) snprintf(many[i], sizeof(many[i]), "k%d", i);
            all &= text_is(lit(many[i], strlen(many[i])), many[i], strlen(many[i]));
        }
    }
    check(all, "content stays right beyond the cache size");
    /* The desktop kernel evaluated 3693 literals after its start (2026-12-24). */
    if (DESKTOP_KERNEL)
        check(test_heap_used == used, "6000 literals evaluated again do not grow the heap");

    expect_stop = 1;
    if (!setjmp(stopped)) rt_string_new(0, -1);
    check(!expect_stop, "negative length stops the kernel");
    expect_stop = 1;
    if (!setjmp(stopped)) lit(hello, (size_t)-1);
    check(!expect_stop, "negative length of a literal stops the kernel");
    return failures != 0;
}
