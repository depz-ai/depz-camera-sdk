// SPDX-License-Identifier: Apache-2.0
//
// Tolerance comparisons in which a non-finite value is a mismatch: the one rule
// of every parity check (open runners, the closed part's runners and engine
// children). |got - want| <= atol + rtol * |want| holds for ANY got when want is
// +-inf (inf <= inf), and every comparison with NaN is false, so `!(d > tol)`
// lets NaN through and std::max(worst, NaN) drops it. Here:
//
// - a non-finite value on either side is a mismatch;
// - except at a position the contract explicitly gives a non-finite value (the
//   caller says so: `allowed`): there both sides must hold the same non-finite
//   class (both NaN, or the same infinity), compared by class, never through the
//   inequality.
//
// The reference's tooling has the same rule in tools/finite_compare.py.
#pragma once

#include <cmath>
#include <cstddef>
#include <limits>

namespace depz::parity {

// Both NaN, or the same infinity.
inline bool same_nonfinite(double got, double want) {
  if (std::isnan(got) || std::isnan(want)) return std::isnan(got) && std::isnan(want);
  return std::isinf(got) && std::isinf(want) && std::signbit(got) == std::signbit(want);
}

// |got - want| <= atol + rtol * |want|, both finite. `allowed`: the contract gives this
// position a non-finite value; then the same non-finite class on both sides matches too.
inline bool within(double got, double want, double atol, double rtol, bool allowed = false) {
  if (!std::isfinite(got) || !std::isfinite(want)) return allowed && same_nonfinite(got, want);
  return std::fabs(got - want) <= atol + rtol * std::fabs(want);
}

// |got - want| <= tol * max(1, |want|) (the vectors' "relative to max(1, |value|)"), both finite.
inline bool within_scaled(double got, double want, double tol) {
  return std::isfinite(got) && std::isfinite(want) && std::fabs(got - want) <= tol * std::fmax(1.0, std::fabs(want));
}

// |got - want| for notes and messages: +inf when either side is not finite (never NaN, so a
// running std::max keeps it).
inline double abs_diff(double got, double want) {
  if (!std::isfinite(got) || !std::isfinite(want)) return std::numeric_limits<double>::infinity();
  return std::fabs(got - want);
}

// An output against its reference, element by element (no allowed non-finite position: no
// engine contract has one).
struct ArrayDiff {
  bool within = true;      // every element within the tolerance (and finite)
  bool bit_exact = true;   // every element the same bits (a non-finite one never counts as exact)
  double max_abs = 0;      // the largest |diff|; +inf when an element is not finite
  size_t nonfinite = 0;    // elements non-finite on either side
};

template <class G, class W>
ArrayDiff compare_arrays(const G *got, const W *want, size_t n, double atol, double rtol) {
  ArrayDiff out;
  for (size_t i = 0; i < n; i++) {
    const double g = static_cast<double>(got[i]), w = static_cast<double>(want[i]);
    const bool finite = std::isfinite(g) && std::isfinite(w);
    if (!finite) out.nonfinite++;
    out.max_abs = std::fmax(out.max_abs, abs_diff(g, w));
    out.within = out.within && within(g, w, atol, rtol);
    out.bit_exact = out.bit_exact && finite && got[i] == want[i] && std::signbit(g) == std::signbit(w);
  }
  return out;
}

}  // namespace depz::parity
