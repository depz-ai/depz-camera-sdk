// SPDX-License-Identifier: Apache-2.0
//
// The reference's arithmetic, where Python's differs from C++'s: integer floor
// division and modulo, round() (halves to even), the true division of two
// integers (correctly rounded, also beyond 2^53), round(x, n). The ports of the
// reference's integer-heavy code (frame timing) use these to give the same
// numbers as the vectors, not only close ones.
//
// Internal: never installed.
#pragma once

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <type_traits>

#include "common/c_number.hpp"
#if defined(_MSC_VER) && !defined(__clang__)
#include <__msvc_int128.hpp>
#endif

namespace depz::py {

// 128-bit integers: products of nanoseconds and clock rates exceed 64 bits. gcc and
// clang have __int128; MSVC has none, its STL's own 128-bit class types (the ones
// behind std::ranges' iota_view, full arithmetic and constexpr) stand in.
#if defined(_MSC_VER) && !defined(__clang__)
using i128 = std::_Signed128;
using u128 = std::_Unsigned128;
#else
__extension__ typedef __int128 i128;
__extension__ typedef unsigned __int128 u128;
#endif

// a // b (b != 0): floor division.
constexpr int64_t floordiv(int64_t a, int64_t b) noexcept {
  int64_t q = a / b;
  if ((a % b != 0) && ((a < 0) != (b < 0))) q -= 1;
  return q;
}
constexpr i128 floordiv(i128 a, i128 b) noexcept {
  i128 q = a / b;
  if ((a % b != 0) && ((a < 0) != (b < 0))) q -= 1;
  return q;
}

// a % b (b != 0): the sign of b.
constexpr int64_t mod(int64_t a, int64_t b) noexcept {
  int64_t r = a % b;
  if (r != 0 && ((r < 0) != (b < 0))) r += b;
  return r;
}
constexpr i128 mod(i128 a, i128 b) noexcept {
  i128 r = a % b;
  if (r != 0 && ((r < 0) != (b < 0))) r += b;
  return r;
}

// Mixed integer types up to 64 bits: as int64_t.
template <class A, class B>
  requires(std::is_integral_v<A> && std::is_integral_v<B> && sizeof(A) <= 8 && sizeof(B) <= 8)
constexpr int64_t floordiv(A a, B b) noexcept {
  return floordiv(static_cast<int64_t>(a), static_cast<int64_t>(b));
}
template <class A, class B>
  requires(std::is_integral_v<A> && std::is_integral_v<B> && sizeof(A) <= 8 && sizeof(B) <= 8)
constexpr int64_t mod(A a, B b) noexcept {
  return mod(static_cast<int64_t>(a), static_cast<int64_t>(b));
}

// int(round(x)): the nearest integer, halves to even (the rounding mode is the
// default one, round-to-nearest-even).
inline int64_t round_int(double x) noexcept { return static_cast<int64_t>(std::nearbyint(x)); }

// round(x) as a float (halves to even).
inline double round_half_even(double x) noexcept { return std::nearbyint(x); }

// int(x) of a float: towards zero.
inline int64_t trunc_int(double x) noexcept { return static_cast<int64_t>(std::trunc(x)); }

// n / d of two Python integers: the exact quotient rounded once to the nearest
// double (halves to even), as Python computes it.
inline double true_div(i128 n, i128 d) noexcept {
  const bool neg = (n < 0) != (d < 0);
  u128 a = static_cast<u128>(n < 0 ? -n : n);
  u128 b = static_cast<u128>(d < 0 ? -d : d);
  if (a == 0) return neg ? -0.0 : 0.0;
  constexpr u128 exact = static_cast<u128>(1) << 53;
  if (a <= exact && b <= exact) {  // both exact doubles: IEEE division rounds once
    // through uint64_t: exact below 2^53, and MSVC's 128-bit class converts to integers only
    const double q = static_cast<double>(static_cast<uint64_t>(a)) / static_cast<double>(static_cast<uint64_t>(b));
    return neg ? -q : q;
  }
  int shift = 0;  // a / b scaled by 2^shift into [2^55, 2^56) (or as close as 128 bits allow)
  constexpr u128 lo = static_cast<u128>(1) << 55;
  constexpr u128 cap = static_cast<u128>(1) << 125;
  while (a / b < lo && a < cap) {
    a <<= 1;
    shift++;
  }
  u128 q = a / b;
  bool sticky = (a % b) != 0;
  while (q >= (lo << 1)) {
    sticky = sticky || (q & 1) != 0;
    q >>= 1;
    shift--;
  }
  // q: 55 or 56 bits; keep 53, the rest decides the rounding
  int drop = 0;
  while ((q >> drop) >= (static_cast<u128>(1) << 53)) drop++;
  const u128 kept = q >> drop;
  const u128 rest = q & ((static_cast<u128>(1) << drop) - 1);
  const u128 half = drop > 0 ? (static_cast<u128>(1) << (drop - 1)) : 0;
  u128 m = kept;
  if (drop > 0) {
    if (rest > half || (rest == half && (sticky || (kept & 1) != 0))) m++;
  }
  const double r = std::ldexp(static_cast<double>(static_cast<uint64_t>(m)), drop - shift);  // m < 2^54
  return neg ? -r : r;
}

// round(x, ndigits) of a float: the decimal rounding of the exact binary value
// (what Python's correctly rounded repr machinery does).
// In the "C" locale (c_number.hpp): a "," decimal point would cut the number short.
inline double round_digits(double x, int ndigits) {
  return depz::cnum::strtod(depz::cnum::printf_double("%.*f", x, ndigits).c_str(), nullptr);
}

}  // namespace depz::py
