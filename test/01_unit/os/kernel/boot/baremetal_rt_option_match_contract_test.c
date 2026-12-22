/* Harness body for baremetal_rt_option_match_contract_test.shs. The runtime
 * definitions extracted from the boot source are placed before this text. */
static int failures;
#define CHECK(cond) do { if (!(cond)) { printf("FAIL %s\n", #cond); failures++; } } while (0)

#define DISC_SOME 4053299545LL
#ifndef DISC_NONE
#define DISC_NONE 2371748697LL
#endif

#ifdef SHIM_ENUM_ID
static RuntimeValue rt_enum_id(RuntimeValue v) { return ((RuntimeEnum *)DECODE_PTR(v))->enum_id; }
#endif

#ifdef IDS_ARE_I32
typedef RuntimeValue EnumNew(int32_t, int32_t, RuntimeValue);
_Static_assert(__builtin_types_compatible_p(__typeof__(rt_enum_new), EnumNew), "rt_enum_new is called (i32, i32, i64)");
_Static_assert(__builtin_types_compatible_p(__typeof__(rt_enum_new_none), EnumNew), "rt_enum_new_none is called (i32, i32, i64)");
#endif

static size_t used;
static void *test_malloc(size_t n)
{
    void *p = _heap + used;
    used = (used + n + 15) & ~(size_t)15;
    return p;
}

int main(void)
{
    static int64_t object[4] __attribute__((aligned(16)));
    RuntimeValue table = ENCODE_PTR(object);

    /* Option has enum id 1; both the ordinal and the hashed tags are in use. */
    int64_t some_tags[2] = {0, DISC_SOME}, none_tags[2] = {1, DISC_NONE};
    for (int i = 0; i < 2; i++) {
        RuntimeValue some = rt_enum_new(1, some_tags[i], table);
        CHECK(rt_unwrap_or_self(some) == table);
        /* Compiled code compares the whole word with the unsigned hash. */
        CHECK(rt_enum_discriminant(some) == some_tags[i]);
        CHECK(!rt_is_none(some) && rt_is_some(some) && !rt_is_none_variant(some));
        /* A present payload stays present whatever its word is. */
        CHECK(!rt_is_none(rt_enum_new(1, some_tags[i], 0)));
        CHECK(rt_is_some(rt_enum_new(1, some_tags[i], 0)));
        CHECK(!rt_is_none(rt_enum_new(1, some_tags[i], NIL_VALUE)));
        CHECK(rt_is_some(rt_enum_new(1, some_tags[i], NIL_VALUE)));
        /* The self-hosted compiler builds None with payload 0, not nil. */
        RuntimeValue payloads[2] = {0, NIL_VALUE};
        for (int j = 0; j < 2; j++) {
            RuntimeValue none = rt_enum_new(1, none_tags[i], payloads[j]);
            CHECK(rt_is_none(none) && !rt_is_some(none) && rt_is_none_variant(none));
            CHECK(rt_unwrap_or_self(none) == payloads[j]);
            CHECK(rt_enum_discriminant(none) == none_tags[i]);
        }
    }

    /* A flat optional is the bare word or nil. */
    CHECK(rt_unwrap_or_self(table) == table);
    CHECK(rt_unwrap_or_self(0) == 0 && rt_unwrap_or_self(88) == 88);
    CHECK(rt_unwrap_or_self(NIL_VALUE) == NIL_VALUE);
    CHECK(rt_is_none_variant(NIL_VALUE) && !rt_is_none_variant(table) && !rt_is_none_variant(0));

    /* User enums and Result are present values and are never unwrapped. */
    RuntimeValue user = rt_enum_new(77, 1, table), result = rt_enum_new(0, 0, table);
    CHECK(rt_unwrap_or_self(user) == user && rt_unwrap_or_self(result) == result);
    CHECK(!rt_is_none_variant(user));

    /* A user variant named None matches a bare None arm and is still itself. */
    RuntimeValue named = rt_enum_new_none(77, 5, table);
    CHECK(rt_is_none_variant(named));
    CHECK(rt_unwrap_or_self(named) == named);
    CHECK(rt_enum_id(named) == 77 && rt_enum_discriminant(named) == 5 && rt_enum_payload(named) == table);

    return failures ? 1 : 0;
}
