#include "timer.h"
#include <iostream>
#define CHECK(expr) do { if (!(expr)) { std::cerr << "Failed: " #expr << " at line " << __LINE__ << '\n'; return 1; } } while (false)
int main() {
    Timer t;
    CHECK(!t.settle(1000));
    t.start(30, 1000);
    const auto first = t.deadline;
    CHECK(!t.settle(first - 1));
    CHECK(t.settle(first));
    CHECK(!t.settle(first));
    CHECK(t.available == 1 && t.remaining(first) == 30 * minute);
    t.useOne(first);
    t.useOne(first);
    CHECK(t.available == 0 && t.deadline == first + 30 * minute);
    t.useOne(t.deadline);
    CHECK(t.available == 0);
    const auto wake = t.deadline + 65 * minute;
    CHECK(t.settle(wake));
    CHECK(t.available == 3 && t.remaining(wake) == 25 * minute);
    t.start(1, wake);
    CHECK(t.available == 3 && t.remaining(wake) == minute);
    t.available = UINT64_MAX;
    CHECK(t.settle(t.deadline));
    CHECK(t.available == UINT64_MAX);
}
