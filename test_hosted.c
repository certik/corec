#include <base/io.h>
#include <platform/platform.h>
#include <test_base.h>

// The test suite linked with the C runtime: the host provides the entry
// point and calls platform_init (built with -DPLATFORM_SKIP_ENTRY). This is
// how a program that has its own `main` uses corec.

int main(int argc, char **argv, char **envp) {
    platform_init(argc, argv, envp);

    // Check for --test-input flag and run stdin test if present
    if (check_test_input_flag()) {
        return 0;
    }

    test_base();

    println(str_lit("=== All tests passed ==="));
    return 0;
}
