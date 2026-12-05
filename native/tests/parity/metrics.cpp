// SPDX-License-Identifier: Apache-2.0
//
// The metrics family (contracts/sdk/metrics_vectors.json, made by
// tools/native/make_metrics_vectors.py from the reference's _RollingCounter and
// _LatencyRing): the pipeline metrics' rates (depz::base::RateCounter,
// src/base/metrics_window.hpp) on the same timelines, read for read, and its p50 / p95
// timings (depz::base::LatencyRing), step for step.
#include <string>

#include "base/metrics_window.hpp"
#include "parity.hpp"

namespace depz::parity {

Result run_metrics(const std::filesystem::path &contracts) {
  Result r;
  const json doc = load(contracts / "sdk" / "metrics_vectors.json");
  for (const json &v : doc.at("cases")) {
    Check c(r, v.at("name").get<std::string>());
    depz::base::RateCounter counter(v.at("start").get<double>());
    const json &want = v.at("rates");
    size_t read = 0;
    for (const json &e : v.at("events")) {
      const double t = e.at(0).get<double>();
      const std::string what = e.at(1).get<std::string>();
      if (what == "tick") {
        counter.tick(e.at(2).get<int64_t>());
      } else if (what == "read") {
        const double got = counter.rate(t);
        if (read < want.size())
          c.close("read " + std::to_string(read) + " at " + std::to_string(t) + " s", got,
                  want.at(read).get<double>(), 1e-12, true, "rate");
        read++;
      } else {
        counter.reset(t);
      }
    }
    c.equal("reads", read, want.size());
  }
  for (const json &v : doc.at("latency_cases")) {
    Check c(r, "latency: " + v.at("name").get<std::string>());
    depz::base::LatencyRing ring;
    const json &want = v.at("p50_p95");
    size_t i = 0;
    for (const json &step : v.at("steps")) {
      if (step.is_string())
        ring.reset();
      else
        for (const json &us : step) ring.add(us.get<int64_t>());
      if (i < want.size()) {
        c.equal("step " + std::to_string(i) + " p50", ring.percentile(0.5), want.at(i).at(0).get<int64_t>());
        c.equal("step " + std::to_string(i) + " p95", ring.percentile(0.95), want.at(i).at(1).get<int64_t>());
      }
      i++;
    }
    c.equal("steps", i, want.size());
  }
  return r;
}

}  // namespace depz::parity
