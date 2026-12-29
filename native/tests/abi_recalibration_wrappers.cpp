// SPDX-License-Identifier: Apache-2.0
//
// depz.hpp's lists of a pipeline's recalibration, for abi_recalibration.cpp, which compares them
// with the C calls' records.
#include <depz/depz.hpp>

#include <vector>

std::vector<depz_recal_sample_t> wrapped_samples(depz_pipeline *p);
std::vector<depz_recal_event_t> wrapped_history(depz_pipeline *p);

std::vector<depz_recal_sample_t> wrapped_samples(depz_pipeline *p) { return depz::Recalibration(p).samples(); }
std::vector<depz_recal_event_t> wrapped_history(depz_pipeline *p) { return depz::Recalibration(p).history(); }
