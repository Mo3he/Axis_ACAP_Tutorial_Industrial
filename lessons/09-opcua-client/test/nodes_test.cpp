// A test of app/nodes.h that runs on any computer:
//   c++ -std=c++17 -Wall -Wextra -Werror -I../app nodes_test.cpp -o nodes_test && ./nodes_test
#include <cstdio>

#include "nodes.h"

static int failures = 0;

#define CHECK(condition)                                           \
    do {                                                           \
        if (!(condition)) {                                        \
            printf("FAILED line %d: %s\n", __LINE__, #condition);  \
            failures++;                                            \
        }                                                          \
    } while (0)

int main() {
    std::string problems;
    auto nodes = parse_nodes("Level=ns=2;s=Tank/Level| Temp = ns=2;s=Tank/Temperature |Count=ns=2;s=Counter", problems);
    CHECK(problems.empty());
    CHECK(nodes.size() == 3);
    CHECK(nodes[0].label == "Level" && nodes[0].id == "ns=2;s=Tank/Level");
    CHECK(nodes[1].label == "Temp" && nodes[1].id == "ns=2;s=Tank/Temperature");

    problems.clear();
    nodes = parse_nodes("nonsense|=ns=2;s=A|B=|C=ns=2;i=7||", problems);
    CHECK(nodes.size() == 1 && nodes[0].label == "C" && nodes[0].id == "ns=2;i=7");
    CHECK(!problems.empty());

    problems.clear();
    nodes = parse_nodes("a=1|b=2|c=3|d=4|e=5|f=6", problems);
    CHECK(nodes.size() == MAX_NODES && !problems.empty());

    CHECK(parse_nodes("", problems).empty());

    CHECK(format_number(52.0) == "52");
    CHECK(format_number(25.3) == "25.3");
    CHECK(format_number(0.04) == "0");
    CHECK(format_reading("Level", true, 52) == "Level 52");
    CHECK(format_reading("Pressure", false, 0) == "Pressure --");

    if (failures == 0) {
        printf("All checks passed\n");
    }
    return failures == 0 ? 0 : 1;
}
