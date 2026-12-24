/* Harness body for baremetal_rt_option_match_contract_test.shs. The runtime
 * definitions extracted from the boot source are placed before this text. */
static int failures;
#define CHECK(cond) do { if (!(cond)) { printf("FAIL %s\n", #cond); failures++; } } while (0)

#ifndef DISC_SOME
#define DISC_SOME 4053299545LL
#endif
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

#ifdef NUMBER_OPTIONS
static int64_t boxed_int;
RuntimeValue rt_value_int(RuntimeValue i) { boxed_int = i; return ENCODE_INT(i); }
int simpleos_int_compare(RuntimeValue a, RuntimeValue b)
{
    int64_t x = DECODE_INT(a), y = DECODE_INT(b);
    return (x > y) - (x < y);
}
static RuntimeString *decode_string(RuntimeValue v)
{
    if (!HAS_HEADER(v)) return NULL;
    RuntimeString *s = (RuntimeString *)DECODE_PTR(v);
    return s->hdr.object_type == HEAP_STRING ? s : NULL;
}
static RuntimeValue test_text(const char *text)
{
    RuntimeString *s = test_malloc(sizeof(*s) + strlen(text));
    s->hdr.type = HEAP_STRING;
    s->len = strlen(text);
    memcpy(s->data, text, s->len);
    return ENCODE_PTR(s);
}
#endif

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

#ifdef NUMBER_OPTIONS
    /* A variant without payload (nil, 0, true, false, raw 1) is one object, however
     * often it is built: a loop that compares a state must not eat the heap. */
    static const RuntimeValue plain[] = {NIL_VALUE, 0, TRUE_VALUE, FALSE_VALUE, 1};
    RuntimeValue one[5], other = rt_enum_new(77, 9, NIL_VALUE), foreign = rt_enum_new(78, 8, NIL_VALUE);
    for (int i = 0; i < 5; i++) one[i] = rt_enum_new(77, 8, plain[i]);
    RuntimeValue none_of_user = rt_enum_new_none(77, 10, NIL_VALUE);
    size_t before = used;
    for (int n = 0; n < 1000; n++) {
        for (int i = 0; i < 5; i++) CHECK(rt_enum_new(77, 8, plain[i]) == one[i]);
        CHECK(rt_enum_new_none(77, 10, NIL_VALUE) == none_of_user);
    }
    CHECK(used == before);
    /* Another type, variant or payload is another value. */
    CHECK(other != one[0] && foreign != one[0] && one[0] != one[1] && one[2] != one[3]);
    CHECK(rt_enum_id(foreign) == 78 && rt_enum_discriminant(other) == 9 && rt_enum_payload(one[3]) == FALSE_VALUE);
    CHECK(rt_is_none_variant(none_of_user) && !rt_is_none_variant(one[0]) && !rt_is_none_variant(other));
    /* A real payload keeps its own object. */
    CHECK(rt_enum_new(77, 1, table) != user);
    /* A slot another CPU has claimed but not filled is passed, not waited for. */
    RuntimeValue probe = rt_enum_new(79, 1, NIL_VALUE);
    size_t home = 0;
    while (home < SHARED_ENUMS && _shared_enums[home].value != probe) home++;
    CHECK(home < SHARED_ENUMS);
    _shared_enums[home].value = 1;
    RuntimeValue later = rt_enum_new(79, 1, NIL_VALUE);
    CHECK(later != probe && rt_enum_new(79, 1, NIL_VALUE) == later && _shared_enums[home].value == 1);
    _shared_enums[home].value = probe;
    CHECK(log_lines == 0);
    /* A full table goes on with new objects and right answers. */
    for (int n = 0; n < 5000; n++) {
        RuntimeValue v = rt_enum_new(1000 + n, n, NIL_VALUE);
        CHECK(rt_enum_id(v) == 1000 + n && rt_enum_discriminant(v) == n && rt_enum_payload(v) == NIL_VALUE);
    }
    CHECK(log_lines == 1);
    before = used;
    CHECK(rt_enum_new(77, 8, NIL_VALUE) == one[0] && used == before);

    /* `text.parse_f64()` and `text.parse_i64()`: nil 0, Some 1, flat float 2,
     * None 4; present when (tag & 3) != 0. */
    double number = 0.886;
    int64_t bits;
    memcpy(&bits, &number, sizeof(bits));
    RuntimeValue flat = rt_value_float(number);
    CHECK(rt_option_float_tag(NIL_VALUE) == 0);
    CHECK(rt_option_float_tag(rt_enum_new(1, DISC_NONE, NIL_VALUE)) == 4);
    CHECK(rt_option_float_tag(rt_enum_new(1, DISC_SOME, bits)) == 1);
    CHECK(rt_option_float_tag(flat) == 2 && rt_option_float_tag(rt_value_float(0.0)) == 2);
    CHECK(rt_option_float_bits(rt_enum_new(1, DISC_SOME, bits)) == bits);
    int64_t flat_bits = rt_option_float_bits(flat);
    double back;
    memcpy(&back, &flat_bits, sizeof(back));
    CHECK(back == rt_value_as_float(flat) && back > 0.8859 && back < 0.8861);
    CHECK(rt_option_float_pack(table, 0, number) == table);
    CHECK(rt_is_none(rt_option_float_pack(0, 0, number)) && rt_is_none(rt_option_float_pack(0, 4, number)));
    CHECK(rt_option_float_pack(0, 2, number) == flat);
    CHECK(rt_unwrap_or_self(rt_option_float_pack(0, 1, number)) == bits);
    CHECK(rt_unwrap_or_self(rt_option_float_pack(0, 3, number)) == flat);
    CHECK(rt_option_float_pack(0, 9, number) == flat && rt_option_float_pack(0, 12, number) == NIL_VALUE);

    RuntimeValue seven = ENCODE_INT(7), minus_two = ENCODE_INT(-2), half = rt_value_float(0.5);
    CHECK(rt_any_sub(seven, minus_two) == ENCODE_INT(9) && rt_any_sub(seven, half) == rt_value_float(6.5));
    CHECK(rt_any_mul(seven, minus_two) == ENCODE_INT(-14) && rt_any_mul(seven, half) == rt_value_float(3.5));
    CHECK(rt_any_div(seven, minus_two) == ENCODE_INT(-3) && rt_any_div(seven, half) == rt_value_float(14.0));
    CHECK(rt_any_div(seven, ENCODE_INT(0)) == ENCODE_INT(0));
    CHECK(rt_any_lt(minus_two, seven) == 1 && rt_any_lt(seven, seven) == 0 && rt_any_lt(seven, half) == 0);
    CHECK(rt_any_gt(seven, half) == 1 && rt_any_gt(seven, seven) == 0);
    CHECK(rt_any_le(seven, seven) == 1 && rt_any_le(seven, half) == 0);
    CHECK(rt_any_ge(seven, seven) == 1 && rt_any_ge(half, seven) == 0);

    static const double floors[][2] = {
        {2.7, 2}, {2.0, 2}, {-2.2, -3}, {-2.0, -2}, {0.3, 0}, {-0.3, -1}, {0, 0},
        {9007199254740993.0, 9007199254740993.0}, {-1e300, -1e300}, {4503599627370495.5, 4503599627370495.0},
    };
    for (size_t i = 0; i < sizeof(floors) / sizeof(floors[0]); i++) {
        if (kernel_floor(floors[i][0]) != floors[i][1]) {
            printf("FAIL floor(%g)\n", floors[i][0]);
            failures++;
        }
    }
    CHECK(__builtin_signbit(kernel_floor(-0.0)));

    static const struct { const char *text; int ok; int64_t value; } ints[] = {
        {"16", 1, 16}, {" -7\n", 1, -7}, {"+3", 1, 3}, {"0", 1, 0},
        {"9223372036854775807", 1, INT64_MAX}, {"-9223372036854775808", 1, INT64_MIN},
        {"9223372036854775808", 0, 0}, {"12x", 0, 0}, {"1 2", 0, 0}, {"-", 0, 0}, {"", 0, 0}, {" ", 0, 0},
    };
    for (size_t i = 0; i < sizeof(ints) / sizeof(ints[0]); i++) {
        RuntimeValue got = rt_string_parse_int(test_text(ints[i].text));
        if (ints[i].ok ? got != ENCODE_INT(ints[i].value) || boxed_int != ints[i].value : got != NIL_VALUE) {
            printf("FAIL rt_string_parse_int(\"%s\")\n", ints[i].text);
            failures++;
        }
    }
    CHECK(rt_string_parse_int(NIL_VALUE) == NIL_VALUE && rt_string_parse_int(ENCODE_INT(5)) == NIL_VALUE);
#endif
    return failures ? 1 : 0;
}
