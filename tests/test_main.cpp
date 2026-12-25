#include "test.hpp"

namespace test {
std::vector<Case>& registry() { static std::vector<Case> cases; return cases; }
int failures = 0;
} // namespace test

int main() {
    int failed_cases = 0;
    for (const auto& c : test::registry()) {
        const int before = test::failures;
        c.fn();
        const bool ok = test::failures == before;
        if (!ok) ++failed_cases;
        std::printf("%s %s\n", ok ? "[ ok ]" : "[FAIL]", c.name);
    }
    std::printf("\n%zu tests, %d failed\n", test::registry().size(), failed_cases);
    return failed_cases == 0 ? 0 : 1;
}
