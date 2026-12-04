#include <base/io.h>
#include <platform/platform.h>
#include <base/arena.h>
#include <base/scratch.h>
#include <base/buddy.h>
#include <base/format.h>
#include <base/hashtable.h>
#include <base/vector.h>
#include <base/string.h>
#include <base/strbuf.h>
#include <base/math.h>
#include <base/mem.h>
#include <base/numconv.h>
#include <base/assert.h>
#include <base/sort.h>
#include <base/regex.h>
#include <test_base.h>
#include <test_numconv_cases.h>

// Define hashtable and vector types for tests
#define MapIntString_HASH(key) ((size_t)(key))
#define MapIntString_EQUAL(key1, key2) ((key1) == (key2))
DEFINE_HASHTABLE_FOR_TYPES(int, string, MapIntString)

#define MapStringInt_HASH(key) (str_hash(key))
#define MapStringInt_EQUAL(key1, key2) (str_eq((key1), (key2)))
DEFINE_HASHTABLE_FOR_TYPES(string, int, MapStringInt)

DEFINE_VECTOR_FOR_TYPE(int, VecInt)
DEFINE_VECTOR_FOR_TYPE(int*, VecIntP)

typedef struct {
    int key;
    int order;
} SortPair;

// Simple print function for base tests
static void print(const char *str) {
    ciovec_t iov = {str, base_strlen(str)};
    write_all(PLATFORM_STDOUT_FD, &iov, 1);
}

// Helper function for inner scratch scope
static char* test_nested_scratch_inner(Arena *outer_arena, bool avoid_conflict) {
    Scratch inner;
    if (avoid_conflict) {
        inner = scratch_begin_avoid_conflict(outer_arena);
    } else {
        inner = scratch_begin();
    }

    // Fill result using outer_arena AFTER inner scratch begins
    char *result = arena_alloc(outer_arena, 50);
    base_strcpy(result, "ABC");
    print("  ARENAS: inner=");
    // Simple pointer printing - just show it's set
    print(inner.arena ? "set" : "null");
    print(", outer=");
    print(outer_arena ? "set" : "null");
    print("\n");

    char *inner_temp = arena_alloc(inner.arena, 50);
    base_strcpy(inner_temp, "Inner temp");
    print("  In inner scratch: ");
    print(inner_temp);
    print("\n");

    if (avoid_conflict) {
        assert(inner.arena != outer_arena);
    } else {
        assert(inner.arena == outer_arena);
    }
    scratch_end(inner);

    return result;
}

// Helper function for outer scratch scope
static void test_nested_scratch_outer(bool avoid_conflict) {
    Scratch outer = scratch_begin();
    char *outer_temp = test_nested_scratch_inner(outer.arena, avoid_conflict);
    char *outer_temp2 = arena_alloc(outer.arena, 50);
    base_strcpy(outer_temp2, "XXX");

    if (avoid_conflict) {
        print("  In outer scratch after inner: ");
        print(outer_temp);
        print("\n");

        // Values are different (correct)
        assert(outer_temp[0] == 'A');
        assert(outer_temp[1] == 'B');
        assert(outer_temp[2] == 'C');

        assert(outer_temp2[0] == 'X');
        assert(outer_temp2[1] == 'X');
        assert(outer_temp2[2] == 'X');

        // and the pointers are different (correct)
        assert(outer_temp != outer_temp2);
    } else {
        print("  In outer scratch after inner: ");
        print(outer_temp);
        print(" (corrupted!)\n");

        // This demonstrates the bug: scratch_begin() without conflict avoidance allows
        // both scopes to share the same arena, and scratch_end(inner) invalidates outer_temp
        // The values are the same (bug)
        assert(outer_temp[0] == 'X');
        assert(outer_temp[1] == 'X');
        assert(outer_temp[2] == 'X');

        assert(outer_temp2[0] == 'X');
        assert(outer_temp2[1] == 'X');
        assert(outer_temp2[2] == 'X');

        // and the pointers are the same (bug)
        assert(outer_temp == outer_temp2);
    }
    scratch_end(outer);
}

void test_platform_heap(void) {
    print("## Testing platform heap operations...\n");
    void* hb = platform_heap_base();
    print("heap_base set\n");

    size_t ms1 = platform_heap_size();
    print("Initial heap size obtained\n");

    void* mg = platform_heap_grow(4 * PLATFORM_WASM_PAGE_SIZE);
    assert((size_t)hb + ms1 == (size_t)mg);

    size_t ms2 = platform_heap_size();
    assert(ms1 + 4*PLATFORM_WASM_PAGE_SIZE == ms2);

    mg = platform_heap_grow(8 * PLATFORM_WASM_PAGE_SIZE);
    assert((size_t)hb + ms2 == (size_t)mg);

    ms2 = platform_heap_size();
    assert(ms1 + (4+8)*PLATFORM_WASM_PAGE_SIZE == ms2);
    print("platform heap tests passed\n");
}

static bool float_close(float a, float b, float tol) {
    float d = a - b;
    if (d < 0) d = -d;
    return d <= tol;
}

static bool double_close(double a, double b, double tol) {
    double d = a - b;
    if (d < 0) d = -d;
    return d <= tol;
}

void test_clock(void) {
    print("## Testing platform_clock_ns...\n");
    uint64_t t0 = platform_clock_ns();
    assert(t0 != 0);
    // Spin until the clock advances: it must be monotonic and actually tick.
    uint64_t t1 = t0;
    for (int i = 0; i < 100000000 && t1 == t0; i++) t1 = platform_clock_ns();
    assert(t1 > t0);
    uint64_t t2 = platform_clock_ns();
    assert(t2 >= t1);
}

void test_math(void) {
    print("## Testing math functions...\n");

    // fast_sqrt / fast_sqrtf — some backends use a Newton-Raphson
    // approximation, so allow ~1e-4 relative error.
    assert(double_close(fast_sqrt(0.0),  0.0,  1e-12));  // x==0 short-circuit
    assert(double_close(fast_sqrt(1.0),  1.0,  1e-4));
    assert(double_close(fast_sqrt(4.0),  2.0,  1e-4));
    assert(double_close(fast_sqrt(2.0),  1.41421356237, 1e-4));
    assert(double_close(fast_sqrt(1e6),  1000.0, 1.0));   // ~1e-3 relative

    assert(float_close(fast_sqrtf(0.0f), 0.0f, 1e-6f));
    assert(float_close(fast_sqrtf(1.0f), 1.0f, 1e-3f));
    assert(float_close(fast_sqrtf(9.0f), 3.0f, 1e-3f));
    assert(float_close(fast_sqrtf(2.0f), 1.41421356f, 1e-3f));

    // fast_sinf
    const float PI = 3.14159265358979323846f;
    assert(float_close(fast_sinf(0.0f),       0.0f, 1e-4f));
    assert(float_close(fast_sinf(PI),         0.0f, 1e-3f));
    assert(float_close(fast_sinf(PI * 0.5f),  1.0f, 1e-4f));
    assert(float_close(fast_sinf(-PI * 0.5f),-1.0f, 1e-4f));
    assert(float_close(fast_sinf(PI * 0.25f), 0.70710678f, 1e-3f));

    // fast_cosf
    assert(float_close(fast_cosf(0.0f),       1.0f, 1e-4f));
    assert(float_close(fast_cosf(PI),        -1.0f, 1e-3f));
    assert(float_close(fast_cosf(PI * 0.5f),  0.0f, 1e-3f));
    assert(float_close(fast_cosf(PI * 0.25f), 0.70710678f, 1e-3f));

    // fast_tanf
    assert(float_close(fast_tanf(0.0f),       0.0f, 1e-4f));
    assert(float_close(fast_tanf(PI * 0.25f), 1.0f, 1e-3f));
    assert(float_close(fast_tanf(-PI * 0.25f),-1.0f, 1e-3f));

    // Periodicity / range reduction
    assert(float_close(fast_sinf(2.0f * PI), 0.0f, 1e-5f));
    assert(float_close(fast_cosf(2.0f * PI), 1.0f, 1e-5f));
    assert(float_close(fast_sinf(10.0f * PI + PI * 0.5f), 1.0f, 1e-5f));

    // Double-precision trig (>= 1e-14 relative accuracy)
    const double PI_D = 3.14159265358979323846;
    assert(double_close(fast_sin(0.0),            0.0, 1e-15));
    assert(double_close(fast_sin(PI_D * 0.5),     1.0, 1e-14));
    assert(double_close(fast_sin(-PI_D * 0.5),   -1.0, 1e-14));
    assert(double_close(fast_sin(PI_D * 0.25),    0.70710678118654752, 1e-14));
    assert(double_close(fast_cos(0.0),            1.0, 1e-15));
    assert(double_close(fast_cos(PI_D),          -1.0, 1e-14));
    assert(double_close(fast_cos(PI_D * 0.25),    0.70710678118654752, 1e-14));
    assert(double_close(fast_tan(0.0),            0.0, 1e-15));
    assert(double_close(fast_tan(PI_D * 0.25),    1.0, 1e-14));
    assert(double_close(fast_tan(-PI_D * 0.25),  -1.0, 1e-14));

    // exp / log / pow (double & float)
    assert(double_close(fast_exp(0.0),            1.0, 1e-15));
    assert(double_close(fast_exp(1.0),            2.7182818284590452, 1e-14));
    assert(double_close(fast_log(1.0),            0.0, 1e-15));
    assert(double_close(fast_log(2.7182818284590452), 1.0, 1e-14));
    assert(double_close(fast_pow(2.0, 10.0),      1024.0, 1e-11));
    assert(double_close(fast_pow(9.0, 0.5),       3.0, 1e-14));
    assert(double_close(fast_pow(-2.0, 3.0),     -8.0, 1e-13));

    assert(float_close(fast_expf(0.0f),           1.0f, 1e-6f));
    assert(float_close(fast_expf(1.0f),           2.7182818f, 1e-5f));
    assert(float_close(fast_logf(1.0f),           0.0f, 1e-6f));
    assert(float_close(fast_logf(2.7182818f),     1.0f, 1e-5f));
    assert(float_close(fast_powf(2.0f, 10.0f),    1024.0f, 1e-3f));
    assert(float_close(fast_powf(9.0f, 0.5f),     3.0f, 1e-5f));

    // floor / ceil / fmod
    assert(base_floor(2.7) == 2.0 && base_floor(-2.7) == -3.0);
    assert(base_ceil(2.1) == 3.0 && base_ceil(-2.1) == -2.0);
    assert(double_close(base_fmod(5.5, 2.0), 1.5, 1e-15));
    assert(base_floorf(2.7f) == 2.0f && base_floorf(-2.7f) == -3.0f);
    assert(base_ceilf(2.1f) == 3.0f && base_ceilf(-2.1f) == -2.0f);
    assert(float_close(base_fmodf(5.5f, 2.0f), 1.5f, 1e-6f));

    print("math tests passed\n");
}

void test_buddy(void) {
    print("## Testing buddy allocator...\n");
    buddy_init();

    // Allocate a small block (will round up to MIN_PAGE_SIZE)
    void* p1 = buddy_alloc(100, NULL);
    if (!p1) {
        print("Allocation failed\n");
        platform_exit(1);
    }
    print("Allocated p1\n");

    // Allocate a larger block
    void* p2 = buddy_alloc(8192, NULL);
    if (!p2) {
        print("Allocation failed\n");
        platform_exit(1);
    }
    print("Allocated p2\n");

    // Free the first block
    buddy_free(p1);
    print("Freed p1\n");

    // Allocate again to demonstrate reuse
    void* p3 = buddy_alloc(200, NULL);
    if (!p3) {
        print("Allocation failed\n");
        platform_exit(1);
    }
    print("Allocated p3\n");

    // Free remaining
    buddy_free(p2);
    buddy_free(p3);
    print("Buddy allocator tests passed\n");
}

void test_arena(void) {
    print("## Testing arena allocator...\n");
    print("Creating a new arena with an initial size of 4KB...\n");
    Arena *main_arena = arena_create(4096);
    if (!main_arena) {
        print("Error: Failed to create the arena.\n");
        platform_exit(1);
    }
    arena_pos_t saved_pos_0 = arena_get_pos(main_arena);

    print("Allocating three strings in the arena...\n");
    char s1[] = "Hello from the Arena!\n";
    char *p_s1 = arena_alloc(main_arena, base_strlen(s1) + 1);
    base_strcpy(p_s1, s1);

    char s2[] = "This is a standalone C program. ";
    char *p_s2 = arena_alloc(main_arena, base_strlen(s2) + 1);
    base_strcpy(p_s2, s2);

    char s3[] = "It works on WASM, Linux, macOS, and Windows.\n";
    char *p_s3 = arena_alloc(main_arena, base_strlen(s3) + 1);
    base_strcpy(p_s3, s3);

    print("Strings allocated. Printing from the arena:\n");
    print(p_s1);
    print(p_s2);
    print(p_s3);

    print("Saving position and making temporary allocations...\n");
    arena_pos_t saved_pos = arena_get_pos(main_arena);

    char s_temp[] = "[--THIS IS A TEMPORARY ALLOCATION THAT WILL BE ROLLED BACK--]";
    char *p_temp = arena_alloc(main_arena, base_strlen(s_temp) + 1);
    base_strcpy(p_temp, s_temp);
    print("Allocated temporary string: ");
    print(p_temp);
    print("\n");

    print("Resetting to saved position...\n");
    arena_reset(main_arena, saved_pos);

    print("Allocating again from the saved position...\n");
    char s4[] = "String 3, allocated after reset.\n";
    char *p_s4 = arena_alloc(main_arena, base_strlen(s4) + 1);
    base_strcpy(p_s4, s4);
    print("Allocated: ");
    print(p_s4);

    print("Final content of the arena (first two strings are still valid):\n");
    print("-> ");
    print(p_s1);
    print(p_s2);
    print(p_s3);
    print(p_s4);

    print("Resetting the arena...\n");
    arena_reset(main_arena, saved_pos_0);
    print("Arena has been reset. Previous pointers are now invalid.\n");
    print("Allocating a new string to show that memory is being reused:\n");

    char s5[] = "This new string overwrites the old data after the reset!\n";
    char *p_s5 = arena_alloc(main_arena, base_strlen(s5) + 1);
    base_strcpy(p_s5, s5);
    print(p_s5);

    // Test typed allocation macros: arena_new and arena_new_array.
    print("Testing arena_new and arena_new_array typed allocation macros...\n");
    typedef struct { int x; double y; char z; } TestStruct;

    TestStruct *one = arena_new(main_arena, TestStruct);
    assert(one != NULL);
    // Verify alignment is at least sufficient for the struct.
    assert(((uintptr_t)one % _Alignof(TestStruct)) == 0);
    one->x = 42;
    one->y = 3.14;
    one->z = 'a';
    assert(one->x == 42);
    assert(one->y == 3.14);
    assert(one->z == 'a');

    int *single_int = arena_new(main_arena, int);
    assert(single_int != NULL);
    *single_int = -7;
    assert(*single_int == -7);

    const size_t N = 16;
    int *ints = arena_new_array(main_arena, int, N);
    assert(ints != NULL);
    for (size_t i = 0; i < N; i++) {
        ints[i] = (int)(i * i);
    }
    for (size_t i = 0; i < N; i++) {
        assert(ints[i] == (int)(i * i));
    }

    // Two adjacent typed-array allocations should not overlap.
    TestStruct *arr_a = arena_new_array(main_arena, TestStruct, 4);
    TestStruct *arr_b = arena_new_array(main_arena, TestStruct, 4);
    assert(arr_a != NULL && arr_b != NULL);
    assert(arr_b >= arr_a + 4 || arr_a >= arr_b + 4);
    for (size_t i = 0; i < 4; i++) {
        arr_a[i].x = (int)i;
        arr_b[i].x = (int)(100 + i);
    }
    for (size_t i = 0; i < 4; i++) {
        assert(arr_a[i].x == (int)i);
        assert(arr_b[i].x == (int)(100 + i));
    }

    // Note: arena_alloc requires size > 0, so arena_new_array with count=0
    // is not supported (would assert on size==0).
    print("arena_new and arena_new_array work correctly.\n");

    print("Freeing the arena...\n");
    arena_destroy(main_arena);
    print("Arena has been completely deallocated and memory returned to the system.\n");

    // Test arena expansion
    print("Testing arena expansion...\n");
    Arena *expand_arena = arena_create(1024); // Small initial size (will be rounded to MIN_CHUNK_SIZE=4096)
    if (!expand_arena) {
        print("Error: Failed to create the arena.\n");
        platform_exit(1);
    }

    // Verify initial state: 1 chunk, at index 0
    assert(arena_chunk_count(expand_arena) == 1);
    assert(arena_current_chunk_index(expand_arena) == 0);
    print("Initial state: 1 chunk, current index 0\n");

    // Allocate data that fits in first chunk
    char *block1 = arena_alloc(expand_arena, 2048);
    base_strcpy(block1, "Block 1 in first chunk");
    print("Allocated block 1: ");
    print(block1);
    print("\n");

    // Still in first chunk
    assert(arena_chunk_count(expand_arena) == 1);
    assert(arena_current_chunk_index(expand_arena) == 0);

    // Force expansion by allocating more than remaining space in first chunk
    // With actual_size optimization, buddy rounds up MIN_CHUNK_SIZE+header to 8192
    // So after 2048, we have ~6000 bytes left. Allocating 7000 forces expansion.
    char *block2 = arena_alloc(expand_arena, 7000);
    if (!block2) {
        print("Error: Failed to expand arena.\n");
        platform_exit(1);
    }
    base_strcpy(block2, "Block 2 forces expansion to second chunk");
    print("Allocated block 2 (forces expansion): ");
    print(block2);
    print("\n");

    // Verify expansion: now 2 chunks, at index 1
    assert(arena_chunk_count(expand_arena) == 2);
    assert(arena_current_chunk_index(expand_arena) == 1);
    print("After expansion: 2 chunks, current index 1\n");

    // Verify both blocks are still valid (proves expansion worked)
    print("Verifying block 1 is still valid: ");
    print(block1);
    print("\n");

    // Allocate another block to confirm arena still works after expansion
    char *block3 = arena_alloc(expand_arena, 256);
    base_strcpy(block3, "Block 3 after expansion");
    print("Allocated block 3: ");
    print(block3);
    print("\n");

    // Still in second chunk
    assert(arena_chunk_count(expand_arena) == 2);
    assert(arena_current_chunk_index(expand_arena) == 1);

    // Verify all blocks are still valid
    assert(block1[0] == 'B');
    assert(block2[0] == 'B');
    assert(block3[0] == 'B');
    print("Arena expansion verified - 2 chunks created, currently at chunk index 1\n");

    // Test reset of expanded arena (multiple chunks)
    print("Testing reset of expanded arena with multiple chunks...\n");
    arena_pos_t pos_after_block1 = arena_get_pos(expand_arena);
    // Note: we need to save position after block1, before expansion

    Arena *reset_test_arena = arena_create(512); // Will be rounded to MIN_CHUNK_SIZE=4096, buddy gives 8192
    char *r1 = arena_alloc(reset_test_arena, 2048);
    base_strcpy(r1, "R1");
    arena_pos_t pos_after_r1 = arena_get_pos(reset_test_arena);

    // Verify we're in chunk 0 with 1 total chunk
    assert(arena_chunk_count(reset_test_arena) == 1);
    assert(arena_current_chunk_index(reset_test_arena) == 0);

    // Force expansion - allocate more than remaining space in first chunk (~6000 bytes left)
    char *r2 = arena_alloc(reset_test_arena, 7000);
    base_strcpy(r2, "R2 in second chunk");

    // Verify expansion occurred: 2 chunks, at index 1
    assert(arena_chunk_count(reset_test_arena) == 2);
    assert(arena_current_chunk_index(reset_test_arena) == 1);

    // Allocate more in expanded chunk
    char *r3 = arena_alloc(reset_test_arena, 512);
    base_strcpy(r3, "R3 also in second chunk");

    // Still in chunk 1
    assert(arena_chunk_count(reset_test_arena) == 2);
    assert(arena_current_chunk_index(reset_test_arena) == 1);

    print("Before reset: r1=");
    print(r1);
    print(", r2=");
    print(r2);
    print(", r3=");
    print(r3);
    print(" (2 chunks, at index 1)\n");

    // Reset to position after r1 (back to first chunk)
    arena_reset(reset_test_arena, pos_after_r1);

    // Verify reset: still 2 chunks total, but back at index 0
    assert(arena_chunk_count(reset_test_arena) == 2);
    assert(arena_current_chunk_index(reset_test_arena) == 0);
    print("After reset: 2 chunks still exist, back at chunk index 0\n");

    // Allocate again - should reuse the space from r2/r3
    char *r4 = arena_alloc(reset_test_arena, 256);
    base_strcpy(r4, "R4 after reset");

    // Still in chunk 0
    assert(arena_current_chunk_index(reset_test_arena) == 0);

    print("After reset and new allocation: r1=");
    print(r1);
    print(", r4=");
    print(r4);
    print("\n");

    assert(r1[0] == 'R' && r1[1] == '1');
    assert(r4[0] == 'R' && r4[1] == '4');
    print("Reset of expanded arena verified - correctly returned to chunk 0\n");

    arena_destroy(expand_arena);
    arena_destroy(reset_test_arena);

    print("Arena allocator tests passed\n");
}

void test_scratch(void) {
    print("## Testing scratch arena...\n");
    print("Creating a new arena for scratch tests...\n");
    Arena *scratch_test_arena = arena_create(4096);
    if (!scratch_test_arena) {
        print("Error: Failed to create the arena.\n");
        platform_exit(1);
    }

    print("Test 1: Basic scratch allocation and cleanup\n");
    char *persistent = arena_alloc(scratch_test_arena, 100);
    base_strcpy(persistent, "This persists");

    {
        Scratch scratch = scratch_begin();
        char *temp1 = arena_alloc(scratch.arena, 50);
        base_strcpy(temp1, "Temporary 1");
        char *temp2 = arena_alloc(scratch.arena, 50);
        base_strcpy(temp2, "Temporary 2");
        print("  Inside scratch: ");
        print(persistent);
        print(", ");
        print(temp1);
        print(", ");
        print(temp2);
        print("\n");
        assert(temp1 != temp2);
        scratch_end(scratch);
    }

    char *after_scratch = arena_alloc(scratch_test_arena, 100);
    base_strcpy(after_scratch, "After scratch");
    print("  After scratch end: ");
    print(persistent);
    print(", ");
    print(after_scratch);
    print("\n");

    print("Test 2: Nested scratch scopes with conflict avoidance\n");
    test_nested_scratch_outer(true);

    print("Test 2b: Nested scratch scopes WITHOUT conflict avoidance\n");
    test_nested_scratch_outer(false);

    print("Test 3: Multiple sequential scratch scopes\n");
    {
        Scratch scratch = scratch_begin();
        char *temp = arena_alloc(scratch.arena, 100);
        base_strcpy(temp, "Iteration 0");
        print("  ");
        print(temp);
        print("\n");
        scratch_end(scratch);
    }
    {
        Scratch scratch = scratch_begin();
        char *temp = arena_alloc(scratch.arena, 100);
        base_strcpy(temp, "Iteration 1");
        print("  ");
        print(temp);
        print("\n");
        scratch_end(scratch);
    }
    {
        Scratch scratch = scratch_begin();
        char *temp = arena_alloc(scratch.arena, 100);
        base_strcpy(temp, "Iteration 2");
        print("  ");
        print(temp);
        print("\n");
        scratch_end(scratch);
    }

    print("Test 4: Verify memory reuse after scratch_end\n");
    arena_pos_t before_reuse = arena_get_pos(scratch_test_arena);
    {
        Scratch scratch = scratch_begin();
        arena_alloc(scratch.arena, 1000);
        scratch_end(scratch);
    }
    arena_pos_t after_reuse = arena_get_pos(scratch_test_arena);
    assert(before_reuse.ptr == after_reuse.ptr);
    print("  Memory position restored correctly\n");

    print("Freeing scratch test arena...\n");
    arena_destroy(scratch_test_arena);

    // Test scratch arena expansion
    print("Test 5: Scratch arena expansion\n");
    {
        Scratch scratch = scratch_begin();

        // Verify we're at the beginning (previous tests may have expanded the arena but we should be reset)
        size_t initial_chunks = arena_chunk_count(scratch.arena);
        assert(arena_current_chunk_index(scratch.arena) == 0);

        // Scratch arenas start with 1024 bytes which gets rounded to MIN_CHUNK_SIZE=4096
        // With actual_size optimization, buddy provides 8192 bytes
        // After alignment, we have ~8100 usable bytes in first chunk
        // Allocate to fill most of it, then force expansion
        char *fill1 = arena_alloc(scratch.arena, 4000);
        char *fill2 = arena_alloc(scratch.arena, 4000);

        // Now allocate more to force expansion
        char *large1 = arena_alloc(scratch.arena, 1000);
        if (!large1) {
            print("Error: Failed to expand scratch arena.\n");
            platform_exit(1);
        }
        large1[0] = 'L';
        large1[1] = '1';
        large1[2] = '\0';

        // Verify expansion: should have more chunks than before
        size_t after_chunks = arena_chunk_count(scratch.arena);
        assert(after_chunks > initial_chunks);
        assert(arena_current_chunk_index(scratch.arena) > 0);

        // Allocate more to confirm expanded scratch still works
        char *large2 = arena_alloc(scratch.arena, 500);
        large2[0] = 'L';
        large2[1] = '2';
        large2[2] = '\0';

        // Verify both allocations are valid
        assert(large1[0] == 'L' && large1[1] == '1');
        assert(large2[0] == 'L' && large2[1] == '2');
        print("  Scratch arena expansion verified\n");

        scratch_end(scratch);
    }

    // Test reset of expanded scratch arena
    print("Test 6: Reset of expanded scratch arena\n");
    {
        Scratch scratch = scratch_begin();

        // After Test 5, the scratch arena may already be expanded
        // We're at index 0 but may have multiple chunks already
        size_t initial_chunks = arena_chunk_count(scratch.arena);
        size_t initial_index = arena_current_chunk_index(scratch.arena);
        assert(initial_index == 0);
        print("  Starting state: ");
        print(initial_chunks == 1 ? "1 chunk" : "2+ chunks");
        print(", at index 0\n");

        // Allocate enough to move through chunks (if multi-chunk) or expand (if single-chunk)
        // With actual_size optimization, we have ~8KB per chunk, so allocate more to force progression
        for (int i = 0; i < 3; i++) {
            arena_alloc(scratch.arena, 3500);
        }

        // Verify we moved forward in chunks
        size_t current_index = arena_current_chunk_index(scratch.arena);
        assert(current_index > initial_index);
        print("  After allocations: moved to chunk index > 0\n");

        // scratch_end should reset back to the initial saved position (chunk 0)
        scratch_end(scratch);
    }

    // Use scratch again - should start fresh at chunk 0
    {
        Scratch scratch = scratch_begin();

        // Back at chunk 0 (chunks still exist but we're at the start)
        assert(arena_current_chunk_index(scratch.arena) == 0);
        print("  After scratch_end: back at chunk index 0\n");

        char *new_alloc = arena_alloc(scratch.arena, 100);
        new_alloc[0] = 'R';
        new_alloc[1] = '\0';
        assert(new_alloc[0] == 'R');
        print("  New allocation after reset: verified\n");
        scratch_end(scratch);
    }

    print("  Reset of expanded scratch arena verified - correctly resets to chunk 0\n");

    print("Scratch arena tests passed\n");
}


void test_format(void) {
    println(str_lit("")); // Test empty string / line
    println(str_lit("## Testing format..."));
    Arena* arena = arena_create(1024*10);
    double pi = 3.1415926535;

    // Example with no arguments
    string fmt = str_lit("Hello!");
    string result = format(arena, fmt);
    assert(str_eq(result, str_lit("Hello!")));
    println(str_lit("No args: {}"), str_to_cstr_copy(arena, result));

    // Example with one argument
    fmt = str_lit("Hello, {}!");
    result = format(arena, fmt, str_lit("world"));
    assert(str_eq(result, str_lit("Hello, world!")));
    println(str_lit("One arg: {}"), str_to_cstr_copy(arena, result));

    fmt = str_lit("Hello, {}!");
    result = format(arena, fmt, 5);
    assert(str_eq(result, str_lit("Hello, 5!")));
    println(str_lit("One arg: {}"), str_to_cstr_copy(arena, result));

    // Example with formatted double
    fmt = str_lit("Value: {:10.5f}");
    result = format(arena, fmt, pi);
    // Note: Double formatting may have slight differences, so we just print it
    println(str_lit("Formatted double: {}"), str_to_cstr_copy(arena, result));

    // Example with formatted char
    fmt = str_lit("Char: |{:^5}|");
    result = format(arena, fmt, 'x');
    assert(str_eq(result, str_lit("Char: | 120 |")));
    println(str_lit("Formatted char: {}"), str_to_cstr_copy(arena, result));

    // Example with multiple arguments
    fmt = str_lit("Hello, {}, {}, {}, {}!");
    result = format(arena, fmt, "world", 35.5, str_lit("XX"), 3);
    println(str_lit("Multiple args: {}"), str_to_cstr_copy(arena, result));
    println(str_lit("Multiple args: {}"), result);

    arena_destroy(arena);
    println(str_lit("Format tests passed"));
}

static void check_snprintf(const char *fmt, double val, const char *expected, const char *label) {
    char buf[32];
    int n = base_snprintf(buf, sizeof(buf), fmt, val);
    (void)n;
    if (!str_eq(str_from_cstr_view(buf), str_from_cstr_view((char*)expected))) {
        println(str_lit("FAIL: {} fmt={} got='{}' expected='{}'"),
                str_from_cstr_view((char*)label),
                str_from_cstr_view((char*)fmt),
                str_from_cstr_view(buf),
                str_from_cstr_view((char*)expected));
        assert(0);
    }
}

// Check base_vsnprintf(fmt, ...) against `expected` with a large buffer, with
// (NULL, 0), and with every truncating size: the return value must always be
// the full length, the output a NUL-terminated prefix, and nothing written
// past `size`.
static void check_fmt(const char *expected, const char *fmt, ...) {
    va_list ap, a;
    va_start(ap, fmt);
    int len = 0;
    while (expected[len]) len++;
    char buf[512];
    for (int size = -1; size <= len + 1; size++) {
        for (int i = 0; i < (int)sizeof(buf); i++) buf[i] = '#';
        va_copy(a, ap);
        int n = size < 0 ? base_vsnprintf(NULL, 0, fmt, a)
                         : base_vsnprintf(buf, (size_t)size, fmt, a);
        va_end(a);
        int keep = size <= 0 ? 0 : (len < size ? len : size - 1);
        bool ok = n == len && (size <= 0 || buf[keep] == '\0');
        for (int i = 0; i < keep; i++) if (buf[i] != expected[i]) ok = false;
        for (int i = size < 0 ? 0 : size; i < (int)sizeof(buf); i++) if (buf[i] != '#') ok = false;
        if (!ok) {
            println(str_lit("FAIL: base_vsnprintf fmt='{}' size={} returned {} expected {} '{}'"),
                    str_from_cstr_view((char*)fmt), size, n, len,
                    str_from_cstr_view((char*)expected));
            assert(0);
        }
    }
    va_end(ap);
}

void test_numconv(void) {
    println(str_lit("## Testing numconv (base_snprintf %f / %e / %g)..."));

    // Flags, width, precision, length modifiers, truncation and (NULL, 0)
    // measuring; the expected strings are checked against libc by
    // test_numconv_libc.c.
#define X(expected, ...) check_fmt(expected, __VA_ARGS__);
    NUMCONV_CASES(X)
#undef X
    {
        volatile double zero = 0.0;
        check_fmt("inf", "%f", 1.0 / zero);
        check_fmt("[  -inf]", "[%6g]", -1.0 / zero);
        check_fmt("[INF]", "[%E]", 1.0 / zero);
    }
    // '#' with a %g carry into the next power of ten; glibc prints "1.e+06"
    // for the tie 999999.5, so this is checked against C here, not glibc.
    check_fmt("1.00000e+07", "%#g", 9999999.9);
    check_fmt("1.00000e+06", "%#g", 999999.7);
    check_fmt("0.13", "%.2f", 0.125);  // half up on the binary value (C: 0.12)
    {
        // Unsupported conversions still consume their argument, so the
        // following conversions stay aligned: %n (nothing is written through
        // the pointer), %a and long double.
        int t = 7;
        check_fmt("xy5", "x%ny%d", &t, 5);
        assert(t == 7);
        check_fmt("[]5", "[%a]%d", 1.5, 5);
        check_fmt("[]6", "[%Lf]%d", (long double)1.5, 6);
    }

    // %f sanity
    check_snprintf("%.2f", 1.5, "1.50", "%f");
    check_snprintf("%.0f", 7.0, "7", "%f no frac");

    // %e: positive, negative, zero, large, tiny
    check_snprintf("%.6e",  1.0,    "1.000000e+00",  "%e one");
    check_snprintf("%.6e", -1.5,   "-1.500000e+00",  "%e neg");
    check_snprintf("%.6e",  0.0,    "0.000000e+00",  "%e zero");
    check_snprintf("%.6e",  1.0e20, "1.000000e+20",  "%e big");
    check_snprintf("%.6e",  1.0e-20,"1.000000e-20",  "%e tiny");

    // %e at non-default precision (rounding)
    check_snprintf("%.2e", 12345.0, "1.23e+04", "%e prec2");
    check_snprintf("%.0e", 1.5,     "2e+00",    "%e prec0");

    // %g: fixed-point formatting with trailing zero and decimal trimming
    check_snprintf("%g",   1.5,    "1.5",   "%g");
    check_snprintf("%g",   1.0,    "1",     "%g trim frac");
    check_snprintf("%g",   0.0,    "0",     "%g zero");
    check_snprintf("%g",  -1.25,   "-1.25", "%g neg");
    check_snprintf("%.3g", 1.25,   "1.25",  "%g precision");

    // %.Ns / %.*s: emit at most N chars from a (possibly non-NUL-terminated)
    // slice. Used widely by callers that print corec `string` views.
    {
        char buf[32];
        int n = base_snprintf(buf, sizeof(buf), "[%.*s]", 3, "abcdef");
        (void)n;
        assert(str_eq(str_from_cstr_view(buf), str_lit("[abc]")));
    }
    {
        char buf[32];
        // Non-NUL-terminated slice: pass an explicit length so we don't
        // walk past the end. The 'X' is poison for any over-read.
        char slice[8] = {'h','i',(char)0,'X','X','X','X','X'};
        int n = base_snprintf(buf, sizeof(buf), "[%.*s]", 2, slice);
        (void)n;
        assert(str_eq(str_from_cstr_view(buf), str_lit("[hi]")));
    }
    {
        char buf[32];
        int n = base_snprintf(buf, sizeof(buf), "[%.3s]", "abcdef");
        (void)n;
        assert(str_eq(str_from_cstr_view(buf), str_lit("[abc]")));
    }

    println(str_lit("numconv tests passed"));
}

void test_io(void) {
    println(str_lit("## Testing io..."));
    Arena* arena = arena_create(1024*20);

    string text;
    bool ok = read_file(arena, str_lit("does not exist"), &text);
    assert(!ok);

    text.size = 0;
    assert(text.size == 0);
    ok = read_file(arena, str_lit("README.md"), &text);
    assert(ok);
    assert(text.size > 100);
    println(str_lit("Read README.md: {} bytes"), text.size);
    println(str_lit("Initial text in README.md:\n{}"), str_substr(text, 0, 100));
    println(str_lit("---"));

    println(str_lit("Hello from io."));

    // write_file creates or truncates and writes the bytes; read it back
    string data = str_lit("line 1\nline 2\r\n\0end");
    assert(write_file(str_lit("test_write_file.txt"), data));
    ok = read_file(arena, str_lit("test_write_file.txt"), &text);
    assert(ok);
    assert(text.size == data.size + 1);
    assert(base_memcmp(text.str, data.str, data.size) == 0);
    assert(write_file(str_lit("test_write_file.txt"), str_lit("short")));
    ok = read_file(arena, str_lit("test_write_file.txt"), &text);
    assert(ok);
    assert(text.size == 6);
    assert(base_memcmp(text.str, "short", 5) == 0);
    assert(write_file(str_lit("test_write_file.txt"), str_lit("")));
    ok = read_file(arena, str_lit("test_write_file.txt"), &text);
    assert(ok && text.size == 1);
    assert(!write_file(str_lit("no_such_dir/x.txt"), str_lit("x")));

    fd_printf(PLATFORM_STDOUT_FD, "fd_printf: %s %d\n", "ok", 1);

    arena_destroy(arena);
    println(str_lit("I/O tests passed"));
}

void test_write_all_empty(void) {
    println(str_lit("## Testing write_all with empty iovecs..."));
    const char* test_file = "test_write_all_empty.txt";
    platform_fd_t fd = platform_path_open(test_file, base_strlen(test_file),
        PLATFORM_RIGHTS_WRITE, PLATFORM_O_CREAT | PLATFORM_O_TRUNC);
    assert(fd >= 0);
    // Nothing at all, a single empty buffer, and empty buffers around data:
    // each must return instead of retrying the 0-byte write forever.
    assert(write_all(fd, NULL, 0) == 0);
    ciovec_t empty = {.buf = "", .buf_len = 0};
    assert(write_all(fd, &empty, 1) == 0);
    ciovec_t mixed[4] = {
        {.buf = "", .buf_len = 0}, {.buf = "ab", .buf_len = 2},
        {.buf = "", .buf_len = 0}, {.buf = "c", .buf_len = 1},
    };
    assert(write_all(fd, mixed, 4) == 0);
    assert(platform_fd_close(fd) == 0);
    fd = platform_path_open(test_file, base_strlen(test_file), PLATFORM_RIGHTS_READ, 0);
    assert(fd >= 0);
    char buf[16] = {0};
    iovec_t riov = {.iov_base = buf, .iov_len = 15};
    size_t nread = 0;
    assert(platform_fd_read(fd, &riov, 1, &nread) == 0);
    assert(nread == 3 && base_memcmp(buf, "abc", 3) == 0);
    assert(platform_fd_close(fd) == 0);
}

void test_file_flags(void) {
    println(str_lit("## Testing file open flags..."));

    const char* test_file = "test_flags.txt";
    const char* test_content = "Hello, World!";
    const char* new_content = "Updated!";

    // Test 1: WRITE | CREAT - Create new file and write
    println(str_lit("Test 1: PLATFORM_RIGHTS_WRITE | PLATFORM_O_CREAT"));
    platform_fd_t fd = platform_path_open(test_file, base_strlen(test_file), PLATFORM_RIGHTS_WRITE, PLATFORM_O_CREAT);
    assert(fd >= 0);
    ciovec_t iov = {.buf = test_content, .buf_len = base_strlen(test_content)};
    size_t nwritten;
    uint32_t ret = platform_fd_write(fd, &iov, 1, &nwritten);
    assert(ret == 0);
    assert(nwritten == base_strlen(test_content));
    assert(platform_fd_close(fd) == 0);
    println(str_lit("  Created and wrote to file"));

    // Test 2: READ - Read from existing file
    println(str_lit("Test 2: PLATFORM_RIGHTS_READ"));
    fd = platform_path_open(test_file, base_strlen(test_file), PLATFORM_RIGHTS_READ, 0);
    assert(fd >= 0);
    char read_buf[100] = {0};
    iovec_t read_iov = {.iov_base = read_buf, .iov_len = 99};
    size_t nread;
    int read_ret = platform_fd_read(fd, &read_iov, 1, &nread);
    assert(read_ret == 0);
    assert(nread == base_strlen(test_content));
    assert(base_memcmp(read_buf, test_content, nread) == 0);
    assert(platform_fd_close(fd) == 0);
    println(str_lit("  Read file successfully: {}"), read_buf);

    // Test 3: WRITE | TRUNC - Truncate and write new content
    println(str_lit("Test 3: PLATFORM_RIGHTS_WRITE | PLATFORM_O_TRUNC"));
    fd = platform_path_open(test_file, base_strlen(test_file), PLATFORM_RIGHTS_WRITE, PLATFORM_O_TRUNC);
    assert(fd >= 0);
    ciovec_t trunc_iov = {.buf = new_content, .buf_len = base_strlen(new_content)};
    ret = platform_fd_write(fd, &trunc_iov, 1, &nwritten);
    assert(ret == 0);
    assert(nwritten == base_strlen(new_content));
    assert(platform_fd_close(fd) == 0);
    println(str_lit("  Truncated and wrote new content"));

    // Test 4: READ - Verify truncation worked
    println(str_lit("Test 4: Verify truncation"));
    fd = platform_path_open(test_file, base_strlen(test_file), PLATFORM_RIGHTS_READ, 0);
    assert(fd >= 0);
    base_memset(read_buf, 0, sizeof(read_buf));
    read_iov.iov_base = read_buf;
    read_iov.iov_len = 99;
    read_ret = platform_fd_read(fd, &read_iov, 1, &nread);
    assert(read_ret == 0);
    assert(nread == base_strlen(new_content));
    assert(base_memcmp(read_buf, new_content, nread) == 0);
    assert(platform_fd_close(fd) == 0);
    println(str_lit("  Verified truncated content: {}"), read_buf);

    // Test 5: RDWR - Read and write with same fd
    println(str_lit("Test 5: PLATFORM_RIGHTS_RDWR"));
    fd = platform_path_open(test_file, base_strlen(test_file), PLATFORM_RIGHTS_RDWR, 0);
    assert(fd >= 0);

    // Read current content
    base_memset(read_buf, 0, sizeof(read_buf));
    read_iov.iov_base = read_buf;
    read_iov.iov_len = 99;
    read_ret = platform_fd_read(fd, &read_iov, 1, &nread);
    assert(read_ret == 0);
    println(str_lit("  Read: {}"), read_buf);

    // Seek back to start
    uint64_t newoffset;
    int seek_ret = platform_fd_seek(fd, 0, PLATFORM_SEEK_SET, &newoffset);
    assert(seek_ret == 0);
    assert(newoffset == 0);

    // Write over it
    const char* rdwr_content = "RDWR!";
    ciovec_t rdwr_iov = {.buf = rdwr_content, .buf_len = base_strlen(rdwr_content)};
    ret = platform_fd_write(fd, &rdwr_iov, 1, &nwritten);
    assert(ret == 0);
    assert(nwritten == base_strlen(rdwr_content));
    assert(platform_fd_close(fd) == 0);
    println(str_lit("  Wrote with RDWR"));

    // Test 6: RDWR | CREAT - Create if doesn't exist
    println(str_lit("Test 6: PLATFORM_RIGHTS_RDWR | PLATFORM_O_CREAT"));
    const char* new_file = "test_rdwr_creat.txt";
    fd = platform_path_open(new_file, base_strlen(new_file), PLATFORM_RIGHTS_RDWR, PLATFORM_O_CREAT);
    assert(fd >= 0);
    const char* creat_content = "Created with RDWR|CREAT";
    ciovec_t creat_iov = {.buf = creat_content, .buf_len = base_strlen(creat_content)};
    ret = platform_fd_write(fd, &creat_iov, 1, &nwritten);
    assert(ret == 0);
    assert(platform_fd_close(fd) == 0);
    println(str_lit("  Created new file with RDWR|CREAT"));

    // Test 7: WRITE | CREAT | TRUNC - All flags combined
    println(str_lit("Test 7: PLATFORM_RIGHTS_WRITE | PLATFORM_O_CREAT | PLATFORM_O_TRUNC"));
    fd = platform_path_open(test_file, base_strlen(test_file), PLATFORM_RIGHTS_WRITE, PLATFORM_O_CREAT | PLATFORM_O_TRUNC);
    assert(fd >= 0);
    const char* final_content = "Final!";
    ciovec_t final_iov = {.buf = final_content, .buf_len = base_strlen(final_content)};
    ret = platform_fd_write(fd, &final_iov, 1, &nwritten);
    assert(ret == 0);
    assert(platform_fd_close(fd) == 0);
    println(str_lit("  Combined flags work correctly"));

    println(str_lit("File open flags tests passed"));
}

void test_hashtable_int_string(void) {
    println(str_lit("## Testing hashtable (int->string)..."));
    Arena* arena = arena_create(1024*10);

    MapIntString ht;
    MapIntString_init(arena, &ht, 16);
    MapIntString_insert(arena, &ht, 42, str_lit("forty-two"));
    string *value = MapIntString_get(&ht, 42);
    assert(value);
    println(str_lit("Value for key 42: {}"), str_to_cstr_copy(arena, *value));

    arena_destroy(arena);
    println(str_lit("Hashtable (int->string) tests passed"));
}

void test_hashtable_string_int(void) {
    println(str_lit("## Testing hashtable (string->int)..."));
    Arena* arena = arena_create(1024*10);

    MapStringInt ht;
    MapStringInt_init(arena, &ht, 16);
    MapStringInt_insert(arena, &ht, str_lit("forty-two"), 42);
    int *value = MapStringInt_get(&ht, str_lit("forty-two"));
    assert(value);
    println(str_lit("Value for key \"forty-two\": {}"), *value);

    arena_destroy(arena);
    println(str_lit("Hashtable (string->int) tests passed"));
}

void test_hashtable_zero_init(void) {
    print("## Testing hashtable (zero-initialized)...\n");
    Arena *arena = arena_create(1024*10);

    MapIntString ht = {0};
    assert(MapIntString_get(&ht, 1) == NULL);
    string *v = MapIntString_insert(arena, &ht, 1, str_lit("one"));
    assert(v && str_eq(*v, str_lit("one")));
    // The returned pointer is the stored value
    *v = str_lit("uno");
    assert(str_eq(*MapIntString_get(&ht, 1), str_lit("uno")));
    // Growth keeps every entry
    for (int i = 2; i < 1000; i++) {
        MapIntString_insert(arena, &ht, i, str_lit("x"));
    }
    assert(ht.size == 999);
    assert(str_eq(*MapIntString_get(&ht, 1), str_lit("uno")));
    assert(MapIntString_get(&ht, 999) != NULL);
    assert(MapIntString_get(&ht, 1000) == NULL);
    // Inserting an existing key replaces its value
    v = MapIntString_insert(arena, &ht, 1, str_lit("eins"));
    assert(ht.size == 999);
    assert(str_eq(*v, str_lit("eins")));

    arena_destroy(arena);
    print("Hashtable (zero-initialized) tests passed\n");
}

void test_vector_int(void) {
    println(str_lit("## Testing vector (int)..."));
    Arena* arena = arena_create(1024*10);

    VecInt v;
    VecInt_reserve(arena, &v, 1);
    assert(v.size == 0);
    VecInt_push_back(arena, &v, 1);
    assert(v.size == 1);
    VecInt_push_back(arena, &v, 2);
    assert(v.size == 2);
    VecInt_push_back(arena, &v, 3);
    assert(v.size == 3);
    assert(v.data[0] == 1);
    assert(v.data[1] == 2);
    assert(v.data[2] == 3);

    arena_destroy(arena);
    println(str_lit("Vector (int) tests passed"));
}

void test_vector_int_ptr(void) {
    println(str_lit("## Testing vector (int*)..."));
    Arena* arena = arena_create(1024*10);

    VecIntP v;
    int i=1, j=2, k=3;
    VecIntP_reserve(arena, &v, 1);
    assert(v.size == 0);
    VecIntP_push_back(arena, &v, &i);
    assert(v.size == 1);
    VecIntP_push_back(arena, &v, &j);
    assert(v.size == 2);
    VecIntP_push_back(arena, &v, &k);
    assert(v.size == 3);
    assert(*v.data[0] == 1);
    assert(*v.data[1] == 2);
    assert(*v.data[2] == 3);
    k = 4;
    assert(*v.data[2] == 4);

    arena_destroy(arena);
    println(str_lit("Vector (int*) tests passed"));
}

void test_arena_alloc_zero(void) {
    print("## Testing arena_alloc_zero...\n");
    Arena *arena = arena_create(1024);
    // Dirty the memory, then reuse it
    arena_pos_t pos = arena_get_pos(arena);
    char *dirty = arena_alloc(arena, 300);
    base_memset(dirty, 0x5a, 300);
    arena_reset(arena, pos);
    char *z = arena_alloc_zero(arena, 300);
    for (int i = 0; i < 300; i++) {
        assert(z[i] == 0);
    }
    int *zi = arena_new_array_zero(arena, int, 1000);
    for (int i = 0; i < 1000; i++) {
        assert(zi[i] == 0);
    }
    SortPair *sp = arena_new_zero(arena, SortPair);
    assert(sp->key == 0 && sp->order == 0);

    // arena_realloc: from NULL, in place while it is the last allocation,
    // copied when it is not, and shrinking
    int *g = arena_realloc(arena, NULL, 0, 4 * sizeof(int));
    for (int i = 0; i < 4; i++) g[i] = i;
    int *g2 = arena_realloc(arena, g, 4 * sizeof(int), 64 * sizeof(int));
    assert(g2 == g);
    for (int i = 4; i < 64; i++) g2[i] = i;
    char *other = arena_alloc(arena, 1);
    other[0] = 'x';
    int *g3 = arena_realloc(arena, g2, 64 * sizeof(int), 128 * sizeof(int));
    assert(g3 != g2);
    for (int i = 0; i < 64; i++) assert(g3[i] == i);
    int *g4 = arena_realloc(arena, g3, 128 * sizeof(int), 8 * sizeof(int));
    assert(g4 == g3);
    for (int i = 0; i < 8; i++) assert(g4[i] == i);
    // Growing past the chunk moves the block
    int *g5 = arena_realloc(arena, g4, 8 * sizeof(int), 100000 * sizeof(int));
    for (int i = 0; i < 8; i++) assert(g5[i] == i);
    assert(other[0] == 'x');
    arena_destroy(arena);
    print("arena_alloc_zero tests passed\n");
}

void test_vector_zero_init(void) {
    print("## Testing vector (zero-initialized)...\n");
    Arena *arena = arena_create(1024*10);

    VecInt v = {0};
    assert(v.size == 0);
    for (int i = 0; i < 100; i++) {
        VecInt_push_back(arena, &v, i);
    }
    assert(v.size == 100);
    for (int i = 0; i < 100; i++) {
        assert(v.data[i] == i);
    }

    arena_destroy(arena);
    print("Vector (zero-initialized) tests passed\n");
}

void test_mem_copy_compare(void) {
    print("## Testing base_memcpy/base_memcmp...\n");
    // Every alignment of source and destination, and lengths across words
    _Alignas(8) unsigned char src[96], dst[96], ref[96];
    for (int i = 0; i < 96; i++) src[i] = (unsigned char)(i * 7 + 3);
    for (int so = 0; so < 9; so++) {
        for (int doff = 0; doff < 9; doff++) {
            for (int n = 0; n <= 70; n++) {
                for (int i = 0; i < 96; i++) dst[i] = ref[i] = 0xee;
                for (int i = 0; i < n; i++) ref[doff + i] = src[so + i];
                void *r = base_memcpy(dst + doff, src + so, (size_t)n);
                assert(r == dst + doff);
                for (int i = 0; i < 96; i++) assert(dst[i] == ref[i]);
                assert(base_memcmp(dst + doff, src + so, (size_t)n) == 0);
                if (n > 0) {
                    // A difference at each position decides the sign
                    for (int k = 0; k < n; k++) {
                        unsigned char old = dst[doff + k];
                        dst[doff + k] = (unsigned char)(old ^ 0x80);
                        int sign = dst[doff + k] > old ? 1 : -1;
                        int c = base_memcmp(dst + doff, src + so, (size_t)n);
                        assert((c > 0 ? 1 : c < 0 ? -1 : 0) == sign);
                        c = base_memcmp(src + so, dst + doff, (size_t)n);
                        assert((c > 0 ? 1 : c < 0 ? -1 : 0) == -sign);
                        dst[doff + k] = old;
                    }
                }
            }
        }
    }
    print("base_memcpy/base_memcmp tests passed\n");
}

static int cmp_int_asc(const void *a, const void *b) {
    int x = *(const int *)a, y = *(const int *)b;
    return x < y ? -1 : x > y;
}


static int cmp_pair_key(const void *a, const void *b) {
    return cmp_int_asc(&((const SortPair *)a)->key, &((const SortPair *)b)->key);
}

void test_sort(void) {
    print("## Testing sort...\n");

    // Empty and single-element arrays are left alone
    int one[1] = {5};
    base_sort(one, 0, sizeof(int), cmp_int_asc);
    base_sort(one, 1, sizeof(int), cmp_int_asc);
    assert(one[0] == 5);

    // Every length around the run size and the merge widths
    int a[300];
    for (int n = 2; n <= 300; n++) {
        uint32_t x = 12345;
        for (int i = 0; i < n; i++) {
            x = x * 1103515245u + 12345u;
            a[i] = (int)((x >> 16) % 50) - 25;
        }
        base_sort(a, (size_t)n, sizeof(int), cmp_int_asc);
        for (int i = 1; i < n; i++) {
            assert(a[i-1] <= a[i]);
        }
    }

    // Stability: equal keys keep their order
    SortPair p[200];
    uint32_t x = 777;
    for (int i = 0; i < 200; i++) {
        x = x * 1103515245u + 12345u;
        p[i].key = (int)((x >> 16) % 7);
        p[i].order = i;
    }
    base_sort(p, 200, sizeof(SortPair), cmp_pair_key);
    for (int i = 1; i < 200; i++) {
        assert(p[i-1].key <= p[i].key);
        if (p[i-1].key == p[i].key) {
            assert(p[i-1].order < p[i].order);
        }
    }

    print("sort tests passed\n");
}

static bool regex_matches(Arena *arena, const char *pattern, const char *text,
        int pos, const char *group0) {
    Regex *re = regex_compile(arena, pattern);
    assert(re);
    int caps[2 * 10];
    assert(regex_ngroups(re) < 10);
    int len = (int)base_strlen(text);
    if (!regex_match(re, text, len, pos, caps)) {
        return false;
    }
    string g = regex_group(text, caps, 0);
    return str_eq(g, str_from_cstr_len_view_const(group0, base_strlen(group0)));
}

void test_regex(void) {
    print("## Testing regex...\n");
    Arena *arena = arena_create(1024*64);

    // Literals, classes, escapes
    assert(regex_matches(arena, "abc", "abcd", 0, "abc"));
    assert(!regex_matches(arena, "abc", "abd", 0, ""));
    assert(regex_matches(arena, "a.c", "axc", 0, "axc"));
    assert(!regex_matches(arena, "a.c", "a\nc", 0, ""));
    assert(regex_matches(arena, "[a-c]+", "abcd", 0, "abc"));
    assert(!regex_matches(arena, "[a-c]", "-", 0, ""));
    assert(regex_matches(arena, "[a-]+", "a-b", 0, "a-"));
    assert(regex_matches(arena, "[^ab]+", "xyza", 0, "xyz"));
    assert(regex_matches(arena, "\\w+", "foo_1 bar", 0, "foo_1"));
    assert(regex_matches(arena, "\\s*\\d+", "  42x", 0, "  42"));
    assert(regex_matches(arena, "[\\w.]+", "a.b c", 0, "a.b"));
    // Greedy and lazy repetitions
    assert(regex_matches(arena, "a.*b", "aXbYb", 0, "aXbYb"));
    assert(regex_matches(arena, "a.*?b", "aXbYb", 0, "aXb"));
    assert(regex_matches(arena, "ab?", "a", 0, "a"));
    assert(regex_matches(arena, "ab??", "ab", 0, "a"));
    assert(!regex_matches(arena, "a+", "b", 0, ""));
    // Alternatives are tried in order (not longest)
    assert(regex_matches(arena, "a|ab", "ab", 0, "a"));
    assert(regex_matches(arena, "(?:ab|a)c", "ac", 0, "ac"));
    // Anchors and word boundaries
    assert(regex_matches(arena, "^a", "a", 0, "a"));
    assert(!regex_matches(arena, "^a", "ba", 1, ""));
    assert(regex_matches(arena, "a$", "a\n", 0, "a"));
    assert(regex_matches(arena, "END\\b", "END x", 0, "END"));
    assert(!regex_matches(arena, "END\\b", "ENDx", 0, ""));
    // Lookaheads
    assert(regex_matches(arena, "(\\w+)=(?![>=])", "a=b", 0, "a="));
    assert(!regex_matches(arena, "(\\w+)=(?![>=])", "a==b", 0, ""));
    assert(regex_matches(arena, "\\w+(?=\\()", "f(x)", 0, "f"));
    // The match starts at `pos`
    assert(regex_matches(arena, "b+", "abbc", 1, "bb"));

    // Groups
    Regex *re = regex_compile(arena, "%(token|keyword)\\s+(?:<(\\w+)>\\s+)?(\\w+)");
    assert(re);
    assert(regex_ngroups(re) == 3);
    int caps[8];
    const char *s = "%token TK_X";
    assert(regex_match(re, s, (int)base_strlen(s), 0, caps));
    assert(str_eq(regex_group(s, caps, 1), str_lit("token")));
    assert(regex_group(s, caps, 2).str == NULL);
    assert(str_eq(regex_group(s, caps, 3), str_lit("TK_X")));
    s = "%keyword <int_suffix> KW_Y";
    assert(regex_match(re, s, (int)base_strlen(s), 0, caps));
    assert(str_eq(regex_group(s, caps, 2), str_lit("int_suffix")));
    assert(str_eq(regex_group(s, caps, 3), str_lit("KW_Y")));
    // A group in a repetition keeps its last iteration
    re = regex_compile(arena, "(?:(\\d)x)+");
    s = "1x2x3";
    assert(regex_match(re, s, (int)base_strlen(s), 0, caps));
    assert(str_eq(regex_group(s, caps, 1), str_lit("2")));

    // Search
    re = regex_compile(arena, "\\d+");
    s = "ab12c";
    assert(regex_search(re, s, (int)base_strlen(s), 0, caps));
    assert(caps[0] == 2 && caps[1] == 4);
    assert(!regex_search(re, s, (int)base_strlen(s), 4, caps));

    // Invalid patterns
    assert(regex_compile(arena, "(ab") == NULL);
    assert(regex_compile(arena, "[ab") == NULL);
    assert(regex_compile(arena, "ab)") == NULL);
    assert(regex_compile(arena, "ab\\") == NULL);

    arena_destroy(arena);
    print("regex tests passed\n");
}

void test_string(void) {
    print("## Testing base string functions...\n");
    Arena *arena = arena_create(4096);

    // Test str_from_cstr_view
    string s1 = str_from_cstr_view("hello");
    assert(s1.size == 5);
    assert(s1.str[0] == 'h');

    // Test str_lit macro
    string s2 = str_lit("world");
    assert(s2.size == 5);

    // Test str_eq
    string s3 = str_lit("hello");
    assert(str_eq(s1, s3));
    assert(!str_eq(s1, s2));

    // Test str_concat
    string s4 = str_concat(arena, s1, str_lit(" "));
    string s5 = str_concat(arena, s4, s2);
    assert(s5.size == 11);
    assert(str_eq(s5, str_lit("hello world")));

    // Test int_to_string
    string s6 = int_to_string(arena, 42);
    assert(str_eq(s6, str_lit("42")));

    string s7 = int_to_string(arena, -123);
    assert(str_eq(s7, str_lit("-123")));

    // Test char_to_string
    string s8 = char_to_string(arena, 'X');
    assert(s8.size == 1);
    assert(s8.str[0] == 'X');

    // Test str_to_cstr_copy
    char *cstr = str_to_cstr_copy(arena, s5);
    assert(cstr[11] == '\0');
    assert(base_strlen(cstr) == 11);

    print("String function tests passed\n");
    arena_destroy(arena);
}

void test_strbuf(void) {
    print("## Testing strbuf...\n");
    Arena *arena = arena_create(4096);

    // 1. strbuf_make: zero-initialised, no allocation.
    strbuf b = strbuf_make();
    assert(b.str == NULL);
    assert(b.size == 0);
    assert(b.cap == 0);

    // 2. First append from a zero-cap buffer allocates STRBUF_MIN_CAP (64).
    strbuf_append(arena, &b, str_lit("hello"));
    assert(b.size == 5);
    assert(b.cap >= 5);
    assert(str_eq(strbuf_to_string(b), str_lit("hello")));

    // 3. Subsequent appends append in place when capacity is available.
    char *prev_buf = b.str;
    strbuf_append(arena, &b, str_lit(" world"));
    assert(b.size == 11);
    assert(str_eq(strbuf_to_string(b), str_lit("hello world")));
    // No growth: still pointing at the original allocation.
    assert(b.str == prev_buf);

    // 4. Growth across at least one doubling boundary copies prior contents.
    strbuf big = strbuf_make();
    for (int i = 0; i < 1000; i++) {
        char c = (char)('a' + (i % 26));
        strbuf_append_char(arena, &big, c);
    }
    assert(big.size == 1000);
    assert(big.cap >= 1000);
    for (int i = 0; i < 1000; i++) {
        assert(big.str[i] == (char)('a' + (i % 26)));
    }

    // 5. strbuf_make_cap pre-reserves capacity.
    strbuf pre = strbuf_make_cap(arena, 256);
    assert(pre.cap == 256);
    assert(pre.size == 0);
    assert(pre.str != NULL);
    char *pre_buf = pre.str;
    // Appending up to 256 bytes must not move the buffer.
    for (int i = 0; i < 256; i++) {
        strbuf_append_char(arena, &pre, 'Q');
    }
    assert(pre.size == 256);
    assert(pre.cap == 256);
    assert(pre.str == pre_buf);
    // The next append crosses the cap and forces a growth + copy.
    strbuf_append_char(arena, &pre, 'Z');
    assert(pre.size == 257);
    assert(pre.cap >= 257);
    assert(pre.str[256] == 'Z');
    assert(pre.str[0] == 'Q');
    assert(pre.str[255] == 'Q');

    // 6. strbuf_make_cap(arena, 0) is a no-op allocation.
    strbuf z = strbuf_make_cap(arena, 0);
    assert(z.str == NULL);
    assert(z.cap == 0);

    // 7. strbuf_reserve grows when requested, no-op when already enough.
    strbuf r = strbuf_make();
    strbuf_reserve(arena, &r, 128);
    assert(r.cap >= 128);
    assert(r.size == 0);
    char *r_buf = r.str;
    strbuf_reserve(arena, &r, 64);
    assert(r.str == r_buf);  // no-op; not moved.

    // 8. strbuf_append_cstr appends a NUL-terminated C string.
    strbuf c = strbuf_make();
    strbuf_append_cstr(arena, &c, "abc");
    strbuf_append_cstr(arena, &c, "de");
    assert(str_eq(strbuf_to_string(c), str_lit("abcde")));

    // 9. strbuf_append_bytes appends raw bytes (including NULs).
    strbuf raw = strbuf_make();
    const unsigned char payload[] = {0xde, 0xad, 0x00, 0xbe, 0xef};
    strbuf_append_bytes(arena, &raw, payload, sizeof(payload));
    assert(raw.size == sizeof(payload));
    assert((unsigned char)raw.str[0] == 0xde);
    assert((unsigned char)raw.str[2] == 0x00);
    assert((unsigned char)raw.str[4] == 0xef);

    // 10. Zero-length append is a no-op.
    strbuf empty = strbuf_make();
    strbuf_append(arena, &empty, str_lit(""));
    assert(empty.size == 0);
    assert(empty.cap == 0);

    // 11. strbuf_printf appends formatted text; strbuf_to_cstr NUL-terminates.
    strbuf f = strbuf_make();
    strbuf_printf(arena, &f, "%s=%d", "x", 42);
    strbuf_printf(arena, &f, "%s", "");
    strbuf_printf(arena, &f, ", %5.2f|%-3s|", 3.14159, "a");
    assert(str_eq(strbuf_to_string(f), str_lit("x=42,  3.14|a  |")));
    char *cs = strbuf_to_cstr(arena, &f);
    assert(base_strcmp(cs, "x=42,  3.14|a  |") == 0);
    assert(f.size == 16);
    strbuf_append_char(arena, &f, '!');
    assert(base_strcmp(strbuf_to_cstr(arena, &f), "x=42,  3.14|a  |!") == 0);
    // Long output grows the buffer
    strbuf g = strbuf_make();
    for (int i = 0; i < 200; i++) {
        strbuf_printf(arena, &g, "%03d", i);
    }
    assert(g.size == 600);
    assert(g.str[597] == '1' && g.str[598] == '9' && g.str[599] == '9');
    strbuf e = strbuf_make();
    assert(base_strcmp(strbuf_to_cstr(arena, &e), "") == 0);

    // 12. str_printf
    string ps = str_printf(arena, "%s:%d:%c", "file", -7, 'z');
    assert(str_eq(ps, str_lit("file:-7:z")));
    assert(ps.str[ps.size] == '\0');
    assert(str_printf(arena, "%s", "").size == 0);

    arena_destroy(arena);
    print("strbuf tests passed\n");
}

void test_std_fds(void) {
    print("## Testing standard file descriptors...\n");

    // Test that PLATFORM_STDOUT_FD works
    const char *msg_stdout = "Testing PLATFORM_STDOUT_FD\n";
    ciovec_t iov_stdout = {.buf = msg_stdout, .buf_len = base_strlen(msg_stdout)};
    size_t nwritten;
    uint32_t ret = platform_fd_write(PLATFORM_STDOUT_FD, &iov_stdout, 1, &nwritten);
    assert(ret == 0);
    assert(nwritten == base_strlen(msg_stdout));
    print("PLATFORM_STDOUT_FD works\n");

    // Test that PLATFORM_STDERR_FD works
    const char *msg_stderr = "Testing PLATFORM_STDERR_FD\n";
    ciovec_t iov_stderr = {.buf = msg_stderr, .buf_len = base_strlen(msg_stderr)};
    ret = platform_fd_write(PLATFORM_STDERR_FD, &iov_stderr, 1, &nwritten);
    assert(ret == 0);
    assert(nwritten == base_strlen(msg_stderr));
    print("PLATFORM_STDERR_FD works\n");

    // Test that file operations don't interfere with standard streams
    // Open a file and verify the returned FD is not 0, 1, or 2
    const char* test_file = "test_std_fds.txt";
    platform_fd_t fd = platform_path_open(test_file, base_strlen(test_file), PLATFORM_RIGHTS_WRITE, PLATFORM_O_CREAT | PLATFORM_O_TRUNC);
    assert(fd >= 0);
    assert(fd != PLATFORM_STDIN_FD);
    assert(fd != PLATFORM_STDOUT_FD);
    assert(fd != PLATFORM_STDERR_FD);
    print("File descriptor is not 0, 1, or 2: ");
    Scratch scratch = scratch_begin();
    println(str_lit("{}"), (int)fd);
    scratch_end(scratch);

    // Write to the file
    const char *file_content = "Test content";
    ciovec_t iov_file = {.buf = file_content, .buf_len = base_strlen(file_content)};
    ret = platform_fd_write(fd, &iov_file, 1, &nwritten);
    assert(ret == 0);
    assert(nwritten == base_strlen(file_content));
    assert(platform_fd_close(fd) == 0);
    print("File write successful\n");

    // Verify stdout/stderr still work after file operations
    const char *msg_after = "stdout works after file ops\n";
    ciovec_t iov_after = {.buf = msg_after, .buf_len = base_strlen(msg_after)};
    ret = platform_fd_write(PLATFORM_STDOUT_FD, &iov_after, 1, &nwritten);
    assert(ret == 0);
    assert(nwritten == base_strlen(msg_after));

    // Test opening multiple files to verify fcntl F_DUPFD works correctly
    // This ensures that even if FD 3 is taken, we can still open more files
    const char* file1 = "test_multi_fd1.txt";
    const char* file2 = "test_multi_fd2.txt";
    const char* file3 = "test_multi_fd3.txt";

    platform_fd_t fd1 = platform_path_open(file1, base_strlen(file1), PLATFORM_RIGHTS_WRITE, PLATFORM_O_CREAT | PLATFORM_O_TRUNC);
    assert(fd1 >= 3);  // Should be >= 3 (not 0, 1, 2)

    platform_fd_t fd2 = platform_path_open(file2, base_strlen(file2), PLATFORM_RIGHTS_WRITE, PLATFORM_O_CREAT | PLATFORM_O_TRUNC);
    assert(fd2 >= 3);  // Should be >= 3
    assert(fd2 != fd1);  // Should be different from fd1

    platform_fd_t fd3 = platform_path_open(file3, base_strlen(file3), PLATFORM_RIGHTS_WRITE, PLATFORM_O_CREAT | PLATFORM_O_TRUNC);
    assert(fd3 >= 3);  // Should be >= 3
    assert(fd3 != fd1 && fd3 != fd2);  // Should be different from both

    // Write to each file to verify they work
    const char* content1 = "File 1";
    const char* content2 = "File 2";
    const char* content3 = "File 3";

    ciovec_t iov1 = {.buf = content1, .buf_len = base_strlen(content1)};
    ciovec_t iov2 = {.buf = content2, .buf_len = base_strlen(content2)};
    ciovec_t iov3 = {.buf = content3, .buf_len = base_strlen(content3)};

    ret = platform_fd_write(fd1, &iov1, 1, &nwritten);
    assert(ret == 0 && nwritten == base_strlen(content1));

    ret = platform_fd_write(fd2, &iov2, 1, &nwritten);
    assert(ret == 0 && nwritten == base_strlen(content2));

    ret = platform_fd_write(fd3, &iov3, 1, &nwritten);
    assert(ret == 0 && nwritten == base_strlen(content3));

    // Close all files
    assert(platform_fd_close(fd1) == 0);
    assert(platform_fd_close(fd2) == 0);
    assert(platform_fd_close(fd3) == 0);

    print("Multiple file opens work correctly\n");

    print("Standard file descriptors tests passed\n");
}

void test_stdin(void) {
    print("## Testing stdin (PLATFORM_STDIN_FD)...\n");

    char buffer[256];
    iovec_t iov = {.iov_base = buffer, .iov_len = sizeof(buffer) - 1};
    size_t nread;
    int ret = platform_fd_read(PLATFORM_STDIN_FD, &iov, 1, &nread);
    assert(ret == 0);
    assert(nread > 0);
    buffer[nread] = '\0';

    // Normalize: strip trailing whitespace (CR, LF, spaces, tabs)
    // to handle platform differences (Windows CRLF vs Unix LF)
    while (nread > 0 && (buffer[nread-1] == '\r' || buffer[nread-1] == '\n' ||
                         buffer[nread-1] == ' ' || buffer[nread-1] == '\t')) {
        nread--;
    }
    buffer[nread] = '\0';

    // Verify we read the expected test data
    const char* expected = "test input data";
    size_t expected_len = base_strlen(expected);

    // Debug output
    print("Read from stdin (length ");
    Arena *debug_arena = arena_create(1024);
    println(str_lit("{}"), (int)nread);
    print("): '");
    print(buffer);
    print("'\n");
    print("Expected (length ");
    println(str_lit("{}"), (int)expected_len);
    print("): '");
    print(expected);
    print("'\n");
    arena_destroy(debug_arena);

    assert(nread == expected_len);
    assert(base_memcmp(buffer, expected, expected_len) == 0);

    print("Read from stdin: ");
    print(buffer);
    print("\n");
    print("stdin test passed\n");
}

void test_args(void) {
    print("## Testing command line arguments...\n");

    // Get argument sizes
    size_t argc, argv_buf_size;
    int ret = platform_args_sizes_get(&argc, &argv_buf_size);
    assert(ret == 0);

    print("argc=");
    Arena *arena = arena_create(4096);
    println(str_lit("{}"), (int)argc);
    print("argv_buf_size=");
    println(str_lit("{}"), (int)argv_buf_size);

    // Allocate buffers
    char** argv = (char**)buddy_alloc(argc * sizeof(char*), NULL);
    char* argv_buf = (char*)buddy_alloc(argv_buf_size, NULL);
    assert(argv != NULL);
    assert(argv_buf != NULL);

    // Get arguments
    ret = platform_args_get(argv, argv_buf);
    assert(ret == 0);

    // Print all arguments
    print("Arguments:\n");
    for (size_t i = 0; i < argc; i++) {
        Scratch scratch = scratch_begin();
        string idx_str = int_to_string(scratch.arena, (int)i);
        print("  argv[");
        print(str_to_cstr_copy(scratch.arena, idx_str));
        print("] = \"");
        print(argv[i]);
        print("\"\n");
        scratch_end(scratch);
    }

    // Verify argc is at least 1 (program name)
    assert(argc >= 1);

    // If `expected_args.txt` exists, treat it as ground-truth from the
    // test harness: each newline-separated line must equal the next
    // argv entry (starting at argv[1]). This catches platform layers
    // that silently drop or reorder argv, because the assertions are
    // driven from a side channel (the file) that does not flow through
    // the platform_args_* path.
    Arena* expected_arena = arena_create(4096);
    string expected;
    if (read_file(expected_arena, str_lit("expected_args.txt"), &expected)) {
        // `expected.size` from read_file includes the trailing '\0'.
        size_t arg_idx = 1;
        size_t line_start = 0;
        for (size_t i = 0; i < expected.size; i++) {
            char c = expected.str[i];
            if (c == '\n' || c == '\0') {
                size_t end = i;
                if (end > line_start && expected.str[end - 1] == '\r') {
                    end--;  // tolerate CRLF
                }
                if (line_start == end && c == '\0') break;  // trailing blank
                assert(arg_idx < argc);
                size_t len = end - line_start;
                assert(base_strlen(argv[arg_idx]) == len);
                for (size_t k = 0; k < len; k++) {
                    assert(argv[arg_idx][k] == expected.str[line_start + k]);
                }
                arg_idx++;
                line_start = i + 1;
            }
        }
        assert(arg_idx == argc);
        print("Verified argv against expected_args.txt: ");
        println(str_lit("{} args"), (int)(argc - 1));
    }
    arena_destroy(expected_arena);

    // Free buffers
    buddy_free(argv);
    buddy_free(argv_buf);
    arena_destroy(arena);

    print("Command line arguments tests passed\n");
}

void test_env(void) {
    print("## Testing environment variables...\n");

    // Get environment sizes
    size_t environ_count, environ_buf_size;
    int ret = platform_environ_sizes_get(&environ_count, &environ_buf_size);
    assert(ret == 0);

    print("environ_count=");
    println(str_lit("{}"), (int)environ_count);
    print("environ_buf_size=");
    println(str_lit("{}"), (int)environ_buf_size);

    // Allocate buffers
    char** environ = NULL;
    char* environ_buf = NULL;
    if (environ_count > 0) {
        environ = (char**)buddy_alloc(environ_count * sizeof(char*), NULL);
        environ_buf = (char*)buddy_alloc(environ_buf_size, NULL);
        assert(environ != NULL);
        assert(environ_buf != NULL);

        ret = platform_environ_get(environ, environ_buf);
        assert(ret == 0);
    }

    // Print all environment entries and validate each contains an '='.
    print("Environment:\n");
    for (size_t i = 0; i < environ_count; i++) {
        Scratch scratch = scratch_begin();
        string idx_str = int_to_string(scratch.arena, (int)i);
        print("  environ[");
        print(str_to_cstr_copy(scratch.arena, idx_str));
        print("] = \"");
        print(environ[i]);
        print("\"\n");
        scratch_end(scratch);

        // Every entry must be a well-formed KEY=VALUE string.
        bool has_eq = false;
        const char* p = environ[i];
        while (*p) {
            if (*p == '=') { has_eq = true; break; }
            p++;
        }
        assert(has_eq);
    }

    // The CI test harness sets COREC_TEST_ENV=corec_test_value before running
    // every backend (native, wasmtime, Node, browser). Verify it's present.
    // This is a side-channel check: the assertion is driven from the OS-level
    // environment (or wasmtime's --env / the host's process.env), so it
    // catches platform layers that silently drop or reorder envp.
    const char* needle = "COREC_TEST_ENV=corec_test_value";
    size_t needle_len = base_strlen(needle);
    bool found = false;
    for (size_t i = 0; i < environ_count; i++) {
        if (base_strlen(environ[i]) == needle_len) {
            bool match = true;
            for (size_t k = 0; k < needle_len; k++) {
                if (environ[i][k] != needle[k]) { match = false; break; }
            }
            if (match) { found = true; break; }
        }
    }
    if (found) {
        print("Verified COREC_TEST_ENV=corec_test_value is present\n");
    } else {
        print("COREC_TEST_ENV=corec_test_value not found (set it in CI or your shell)\n");
        assert(found);
    }

    if (environ) buddy_free(environ);
    if (environ_buf) buddy_free(environ_buf);

    print("Environment variables tests passed\n");
}

int check_test_input_flag(void) {
    // Get command line arguments to check for --test-input flag
    size_t argc, argv_buf_size;
    int ret = platform_args_sizes_get(&argc, &argv_buf_size);

    if (ret == 0 && argc > 1) {
        char** argv = (char**)buddy_alloc(argc * sizeof(char*), NULL);
        char* argv_buf = (char*)buddy_alloc(argv_buf_size, NULL);

        if (argv && argv_buf) {
            platform_args_get(argv, argv_buf);

            // Check if first argument is --test-input
            if (base_strcmp(argv[1], "--test-input") == 0) {
                test_stdin();
                buddy_free(argv);
                buddy_free(argv_buf);
                return 1;
            }

            buddy_free(argv);
            buddy_free(argv_buf);
        }
    }

    return 0;
}

void test_base(void) {
    print("=== base tests ===\n");

    test_platform_heap();
    test_clock();
    test_math();
    test_buddy();
    test_arena();
    test_scratch();
    test_format();
    test_numconv();
    test_io();
    test_write_all_empty();
    test_file_flags();
    test_hashtable_int_string();
    test_hashtable_string_int();
    test_hashtable_zero_init();
    test_vector_int();
    test_vector_int_ptr();
    test_arena_alloc_zero();
    test_vector_zero_init();
    test_mem_copy_compare();
    test_sort();
    test_regex();
    test_string();
    test_strbuf();
    test_std_fds();
    test_args();
    test_env();

    print("base tests passed\n\n");
}
