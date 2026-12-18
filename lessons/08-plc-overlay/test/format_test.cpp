// Host test for app/format.h: g++ -std=c++17 -Wall -Wextra -Werror -I../app format_test.cpp && ./a.out
#include <cstdio>
#include <cstdlib>

#include "format.h"

static int failures = 0;

static void expect(const std::string& got, const std::string& want) {
    if (got != want) {
        printf("FAIL: got \"%s\", wanted \"%s\"\n", got.c_str(), want.c_str());
        failures++;
    }
}

int main() {
    const uint16_t values[4] = {52, 253, 120, 65535};
    const int scales[4]      = {1, 10, 1, 100};

    expect(format_text("Tank {1} pct  Temp {2} C", values, 4, scales), "Tank 52 pct  Temp 25.3 C");
    expect(format_text("{4} {3} {2} {1}", values, 4, scales), "655.35 120 25.3 52");
    expect(format_text("no values", values, 4, scales), "no values");
    expect(format_text("{3} and {5} and {x} and {", values, 2, scales), "? and {5} and {x} and {");
    expect(format_value(5, 10), "0.5");
    expect(format_value(5, 100), "0.05");
    expect(format_value(5, 1000), "0.005");
    expect(format_value(7, 3), "2.33");
    expect(format_value(7, 0), "7");
    expect(format_value(0, 10), "0.0");

    if (highest_placeholder("Tank {1}  Temp {2}") != 2 || highest_placeholder("none") != 0 ||
        highest_placeholder("{4}{1}") != 4 || highest_placeholder("{5}") != 0) {
        printf("FAIL: highest_placeholder\n");
        failures++;
    }
    printf(failures ? "%d failed\n" : "all passed\n", failures);
    return failures ? EXIT_FAILURE : EXIT_SUCCESS;
}
