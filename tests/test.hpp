#pragma once

#include <cmath>
#include <cstdio>
#include <functional>
#include <vector>

namespace test {
struct Case { const char* name; void (*fn)(); };
std::vector<Case>& registry();
extern int failures;
struct Register { Register(const char* name, void (*fn)()) { registry().push_back({name, fn}); } };
} // namespace test

#define TEST(name) \
    static void name(); \
    static test::Register name##_register(#name, name); \
    static void name()

#define CHECK(cond) \
    do { if (!(cond)) { ++test::failures; std::printf("  FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); } } while (0)
#define CHECK_EQ(a, b) CHECK((a) == (b))
#define CHECK_NEAR(a, b, eps) CHECK(std::fabs((a) - (b)) <= (eps))
