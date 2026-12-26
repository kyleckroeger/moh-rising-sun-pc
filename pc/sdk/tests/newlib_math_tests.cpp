// The game's C library's maths as the port builds it (pc/newlib_math.h), against the original's machine code.

#include <bit>
#include <cmath>
#include <cstdint>
#include <cstdio>

#include "test.hpp"

#include <pc/newlib_math.h>

namespace {

struct Function {
  float (*f1)(float) = nullptr;
  float (*f2)(float, float) = nullptr;
  double (*d1)(double) = nullptr;
  double (*d2)(double, double) = nullptr;
  Function(float (*f)(float)) : f1(f) {}
  Function(float (*f)(float, float)) : f2(f) {}
  Function(double (*f)(double)) : d1(f) {}
  Function(double (*f)(double, double)) : d2(f) {}

  std::uint64_t operator()(const std::uint64_t* a) const {
    const auto f = [&](int i) { return std::bit_cast<float>(static_cast<std::uint32_t>(a[i])); };
    const auto d = [&](int i) { return std::bit_cast<double>(a[i]); };
    return f1   ? std::bit_cast<std::uint32_t>(f1(f(0)))
           : f2 ? std::bit_cast<std::uint32_t>(f2(f(0), f(1)))
           : d1 ? std::bit_cast<std::uint64_t>(d1(d(0)))
                : std::bit_cast<std::uint64_t>(d2(d(0), d(1)));
  }
};

struct Row {
  Function function;
  std::uint64_t arguments[2];
  std::uint64_t result;
};

const Row kRows[] = {
#include "newlib_math_vectors.inc"
};

}  // namespace

TEST(newlib, matches_the_original_machine_code) {
  int wrong = 0;
  for (const Row& row : kRows) {
    const std::uint64_t got = row.function(row.arguments);
    if (got != row.result && ++wrong <= 40) {
      std::printf("row %d: %llx %llx gives %llx, not %llx\n", static_cast<int>(&row - kRows),
                  static_cast<unsigned long long>(row.arguments[0]), static_cast<unsigned long long>(row.arguments[1]),
                  static_cast<unsigned long long>(got), static_cast<unsigned long long>(row.result));
    }
  }
  CHECK(wrong == 0);
}
