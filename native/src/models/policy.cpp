// SPDX-License-Identifier: Apache-2.0
//
// The compatibility rule and model_support: the reference's
// inference/_compat_rule.py and engines/model_policy.py, line for line (the
// messages are the reference's; contracts/model-support/vectors.json checks them).
#include "models/policy.hpp"

#include <algorithm>
#include <cctype>
#include <cstdlib>

namespace depz::models {

namespace {

std::string lower(std::string s) {
  for (char &c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  return s;
}

std::string upper(std::string s) {
  for (char &c : s) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
  return s;
}

// str.partition("-")[2]
std::string tail_of(const std::string &slug) {
  const size_t dash = slug.find('-');
  return dash == std::string::npos ? std::string() : slug.substr(dash + 1);
}

bool has_text(const std::optional<std::string> &s) { return s.has_value() && !s->empty(); }

std::optional<Size> size_or_variant(const ModelBase &base, const std::string &family, const std::string *variant,
                                    std::optional<Size> input_size) {
  if (input_size) return input_size;
  if (variant == nullptr) return std::nullopt;
  return base.variant_size(family, *variant);
}

using Refusal = std::optional<std::pair<std::string, std::string>>;  // (code, reason)

// TENSORRT_PRECISION: family (or "family/variant") -> the lowest precision verified on some GPU, nullopt
// when not offered; the entries of engine "tensorrt" exactly, not "*", the last one wins.
std::map<std::string, std::optional<std::string>> tensorrt_table(const ModelBase &base) {
  std::map<std::string, std::optional<std::string>> t;
  for (const auto &e : base.compat()) {
    if (e.engine != "tensorrt" || e.family == "*" || !runtime_applies(e, "")) continue;
    t[e.family] = e.status == "offered" ? e.precision : std::nullopt;
  }
  return t;
}

Refusal min_input_refusal(const ModelBase &base, const std::string &family, const std::string *variant,
                          const std::string &engine, std::optional<Size> input_size) {
  const CompatEntry *e = compat_entry(base.compat(), family, engine, variant);
  if (e == nullptr || !has_text(e->min_input)) return std::nullopt;
  const std::optional<Size> floor = parse_size(*e->min_input);
  if (!floor) return std::nullopt;
  const std::optional<Size> size = size_or_variant(base, family, variant, input_size);
  if (!size || (size->h >= floor->h && size->w >= floor->w)) return std::nullopt;
  if (has_text(e->reason)) return std::make_pair(std::string("below_min_input"), *e->reason);
  return std::make_pair(std::string("below_min_input"),
                        size_text(*size) + " is below the smallest input this engine computes correctly for this model (" +
                            size_text(*floor) + ")");
}

Refusal max_input_refusal(const ModelBase &base, const std::string &family, const std::string *variant,
                          const std::string &engine, std::optional<Size> input_size,
                          const std::optional<std::string> &precision) {
  const CompatEntry *e = compat_entry(base.compat(), family, engine, variant);
  if (e == nullptr || e->refused_from.empty()) return std::nullopt;
  const std::optional<Size> size = size_or_variant(base, family, variant, input_size);
  if (!size) return std::nullopt;
  for (const auto &lim : e->refused_from) {
    if (lim.precision && lim.precision != precision) continue;
    if (size->h >= lim.size.h || size->w >= lim.size.w) {
      if (has_text(lim.reason)) return std::make_pair(std::string("input_too_large"), *lim.reason);
      return std::make_pair(std::string("input_too_large"), size_text(*size) + " is too large for this engine (" +
                                                                size_text(lim.size) + " and up are not offered)");
    }
  }
  return std::nullopt;
}

Refusal rknn_refusal(const ModelBase &base, const std::string &family, const std::string *variant,
                     std::optional<Size> input_size, const std::optional<std::string> &platform) {
  if (auto why = refusal(base, family, "rknn-npu", variant)) return std::make_pair(std::string("not_offered"), *why);
  const std::optional<Size> size = size_or_variant(base, family, variant, input_size);
  if (!size) return std::nullopt;
  const auto cpu = base.rknn_cpu_ops(family, platform, *size);
  if (!cpu.empty()) {
    int64_t n = 0;
    std::string ops;
    for (const auto &[op, k] : cpu) {
      n += k;
      ops += (ops.empty() ? "" : ", ") + op + " " + std::to_string(k);
    }
    return std::make_pair(std::string("cpu_layers"),
                          size_text(*size) + " is not offered on the Rockchip NPU (" + platform.value_or("None") +
                              "): its file runs " + std::to_string(n) + " layer(s) on the board's CPU (" + ops +
                              "), not the NPU. Use another engine.");
  }
  const std::vector<Size> sizes = base.prebuilt_sizes(family, platform, "rknn-npu");
  if (std::find(sizes.begin(), sizes.end(), *size) != sizes.end()) return std::nullopt;
  const std::optional<BoardMeasure> m = base.board_accuracy(family, platform, *size, "rknn");
  const std::string p = platform.value_or("None");
  if (m && !m->within_tolerance)
    return std::make_pair(std::string("out_of_tolerance"),
                          size_text(*size) + " is not offered on the Rockchip NPU (" + p + "): measured on a board (" +
                              m->board + ", " + m->date + ") its result is " + m->mean_px +
                              " px on average from full precision, " + m->gt1px_pct +
                              " % of pixels off by more than 1 px - outside the tolerance. Use another size.");
  if (sizes.empty())
    return std::make_pair(std::string("no_files_for_device"),
                          "No model files are built for this Rockchip NPU (" +
                              (platform && !platform->empty() ? *platform : std::string("unknown processor")) + ").");
  return std::make_pair(std::string("size_not_built"),
                        size_text(*size) + " is not built for the Rockchip NPU (" + p + ").");
}

// model_policy._litert_refusal: LiteRT's GPU runs only the .tflite files DEPZ built, one per size
// (artifacts.json engine "litert", platform "any").
Refusal litert_refusal(const ModelBase &base, const std::string &family, const std::string *variant,
                       const std::string &engine, std::optional<Size> input_size) {
  if (auto why = refusal(base, family, engine, variant)) return std::make_pair(std::string("not_offered"), *why);
  const std::optional<std::string> any("any");
  if (base.family_neural(family) != std::optional<bool>(false) && !base.has_engine_artifact(family, engine))
    return std::make_pair(std::string("no_files_for_device"),
                          "No model files of this model are built for " + engine +
                              ": it runs only the models DEPZ built files for.");
  const std::optional<Size> size = size_or_variant(base, family, variant, input_size);
  if (!size) return std::nullopt;
  const std::vector<Size> sizes = base.prebuilt_sizes(family, any, engine);
  if (std::find(sizes.begin(), sizes.end(), *size) != sizes.end()) return std::nullopt;
  const std::optional<BoardMeasure> m = base.board_accuracy(family, any, *size, "litert");
  if (m && !m->within_tolerance)
    return std::make_pair(std::string("out_of_tolerance"),
                          size_text(*size) + " is not offered on " + engine + ": measured on a board (" + m->board +
                              ", " + m->date + ") its result is " + m->mean_px +
                              " px on average from full precision, " + m->gt1px_pct +
                              " % of pixels off by more than 1 px - outside the tolerance. Use another size.");
  return std::make_pair(std::string("size_not_built"), size_text(*size) + " is not built for " + engine + ".");
}

const char *const kPrecisionOrder[] = {"fp16", "fp32"};  // lower precision first

int precision_index(const std::string &p) {
  for (int i = 0; i < 2; i++)
    if (p == kPrecisionOrder[i]) return i;
  return -1;
}

bool has_tensorrt_entry(const std::map<std::string, std::optional<std::string>> &t, const std::string &family,
                        const std::string *variant) {
  return t.count(family) || (variant != nullptr && t.count(family + "/" + *variant));
}

// model_policy._table_precision: TENSORRT_PRECISION of the variant, else of the family.
std::optional<std::string> table_precision(const std::map<std::string, std::optional<std::string>> &t,
                                           const std::string &family, const std::string *variant) {
  if (variant != nullptr)
    if (auto it = t.find(family + "/" + *variant); it != t.end()) return it->second;
  if (auto it = t.find(family); it != t.end()) return it->second;
  return std::nullopt;
}

// model_policy._below: `asked` is a lower precision than `verified`.
bool below(const std::string &asked, const std::optional<std::string> &verified) {
  if (!verified) return false;
  const int v = precision_index(*verified), a = precision_index(asked);
  return v >= 0 && a >= 0 && a < v;
}

// A precision verified on other GPU archs only is not refused (model_support: not verified).
Refusal tensorrt_refusal(const ModelBase &base, const std::string &family, const std::string *variant,
                         const std::string &engine) {
  const auto table = tensorrt_table(base);
  if (!has_tensorrt_entry(table, family, variant)) return std::nullopt;
  const std::optional<std::string> verified = table_precision(table, family, variant);
  if (!verified) {
    auto why = refusal(base, family, engine, variant);
    return std::make_pair(std::string("not_offered"), why ? *why : std::string("Not verified on TensorRT."));
  }
  const std::string asked = lower(tail_of(engine));
  if (below(asked, verified))
    return std::make_pair(std::string("precision_not_verified"), "Verified on TensorRT in " + upper(*verified) +
                                                                     " only: " + upper(asked) +
                                                                     " computes this model less accurately.");
  return std::nullopt;
}

Refusal refusal_of(const ModelBase &base, const std::string &family, const std::string *variant,
                   const std::string &engine, std::optional<Size> input_size,
                   const std::optional<std::string> &precision, const std::optional<std::string> &platform) {
  const std::string kind = engine_kind(engine);
  if (kind == "rknn") return rknn_refusal(base, family, variant, input_size, platform);
  if (kind == "litert") return litert_refusal(base, family, variant, engine, input_size);
  if (kind == "tensorrt") {
    if (auto r = tensorrt_refusal(base, family, variant, engine)) return r;
    return max_input_refusal(base, family, variant, engine, input_size, lower(tail_of(engine)));
  }
  // MNN runs only the files DEPZ built (artifacts.json); a classical matcher runs on no
  // engine and is not refused.
  if (base.runs_artifacts(engine) && base.family_neural(family) != std::optional<bool>(false) &&
      !base.has_engine_artifact(family, engine))
    return std::make_pair(std::string("no_prebuilt_file"),
                          "DEPZ built no file of this model for " + engine +
                              ": it runs only the models DEPZ built files for.");
  if (auto why = refusal(base, family, engine, variant)) return std::make_pair(std::string("not_offered"), *why);
  if (auto r = min_input_refusal(base, family, variant, engine, input_size)) return r;
  return max_input_refusal(base, family, variant, engine, input_size, precision);
}

}  // namespace

std::optional<Size> parse_size(const std::string &wxh) {
  const size_t x = lower(wxh).find('x');
  if (x == std::string::npos || x == 0 || x + 1 >= wxh.size()) return std::nullopt;
  char *end = nullptr;
  const std::string w = wxh.substr(0, x), h = wxh.substr(x + 1);
  const long wv = std::strtol(w.c_str(), &end, 10);
  if (*end) return std::nullopt;
  const long hv = std::strtol(h.c_str(), &end, 10);
  if (*end) return std::nullopt;
  return Size{static_cast<int>(hv), static_cast<int>(wv)};
}

std::string size_text(const Size &s) { return std::to_string(s.w) + "x" + std::to_string(s.h); }

std::optional<std::string> precision_on_gpu(const CompatEntry &e, const std::string &gpu_arch) {
  if (e.verified_on.empty() ||
      std::find(e.verified_on.begin(), e.verified_on.end(), gpu_arch) != e.verified_on.end())
    return e.precision;
  return e.precision_elsewhere;
}

bool engine_matches(const std::string &pattern, const std::string &engine_slug) {
  if (pattern == engine_slug) return true;
  const std::string head = engine_slug.substr(0, engine_slug.find('.'));
  return head == pattern || (pattern.find('-') == std::string::npos && engine_slug.rfind(pattern + "-", 0) == 0);
}

namespace {

// _compat_rule._version_numbers: the leading numbers of a version ("1.26.0.dev1" -> 1, 26, 0).
std::vector<long> version_numbers(const std::string &text) {
  std::vector<long> out;
  size_t i = 0;
  while (i < text.size()) {
    size_t j = i;
    while (j < text.size() && std::isdigit(static_cast<unsigned char>(text[j])) != 0) j++;
    if (j == i) break;
    out.push_back(std::strtol(text.substr(i, j - i).c_str(), nullptr, 10));
    if (j >= text.size() || text[j] != '.') break;
    i = j + 1;
  }
  return out;
}

}  // namespace

bool runtime_applies(const CompatEntry &e, const std::string &runtime_version) {
  if (!has_text(e.runtime_below)) return true;
  std::vector<long> v = version_numbers(runtime_version);
  if (v.empty()) return false;
  std::vector<long> limit = version_numbers(*e.runtime_below);
  const size_t n = std::max(v.size(), limit.size());
  v.resize(n, 0);
  limit.resize(n, 0);
  return v < limit;
}

bool runtime_asked(const std::vector<CompatEntry> &entries, const std::string &family,
                   const std::string &engine_slug, const std::string *variant) {
  return std::any_of(entries.begin(), entries.end(), [&](const CompatEntry &e) {
    return has_text(e.runtime_below) && engine_matches(e.engine, engine_slug) &&
           (e.family == "*" || e.family == family || (variant != nullptr && e.family == family + "/" + *variant));
  });
}

RuntimeView::RuntimeView(const ModelBase &base, const RuntimeVersions &runtimes, std::string device)
    : base_(base), device_(std::move(device)) {
  for (const auto &e : base.compat()) {
    if (has_text(e.runtime_below)) {
      const auto it = runtimes.find(e.engine);  // a whole slug (export_contracts refuses a pattern)
      if (!runtime_applies(e, it == runtimes.end() ? std::string() : it->second)) continue;
      // it applies to this host's runtime: from here on an entry like any other (compat_entry
      // skips one that still carries runtime_below: a runtime nobody asked is unknown)
      entries_.push_back(e);
      entries_.back().runtime_below.reset();
      continue;
    }
    entries_.push_back(e);
  }
}

const CompatEntry *compat_entry(const std::vector<CompatEntry> &entries, const std::string &family,
                                const std::string &engine_slug, const std::string *variant) {
  if (engine_slug.empty()) return nullptr;
  const CompatEntry *best = nullptr;
  int rank = -1;
  for (const auto &e : entries) {
    if (!engine_matches(e.engine, engine_slug)) continue;
    if (e.status == "never" && e.precision) continue;
    if (!runtime_applies(e, "")) continue;  // runtime_below, no runtime known (RuntimeView knows it)
    int r;
    if (variant != nullptr && e.family == family + "/" + *variant) r = 2;
    else if (e.family == family) r = 1;
    else if (e.family == "*") r = 0;
    else continue;
    if (r > rank) {
      best = &e;
      rank = r;
    }
  }
  return best;
}

std::string engine_kind(const std::string &engine_slug) { return lower(engine_slug.substr(0, engine_slug.find('-'))); }

std::optional<std::string> canonical_engine_slug(const ModelBase &base, const std::string &engine_slug) {
  const size_t dash = engine_slug.find('-');
  if (dash != std::string::npos && dash + 1 == engine_slug.size()) return std::nullopt;
  const std::string kind = lower(engine_slug.substr(0, dash));
  const std::optional<std::string> tail_case = base.tail_case(kind);
  if (!tail_case) return std::nullopt;
  if (dash == std::string::npos) return kind;  // a bare kind: mnn
  const std::string tail = engine_slug.substr(dash + 1);
  return kind + "-" + (*tail_case == "upper" ? upper(tail) : lower(tail));
}

bool engine_known(const ModelBase &base, const std::string &canonical_slug) {
  std::string name = canonical_slug;
  const size_t dot = name.find('.');
  if (dot != std::string::npos && engine_kind(name) == "openvino") {
    const std::string number = name.substr(dot + 1);
    if (!number.empty() && std::all_of(number.begin(), number.end(),
                                       [](unsigned char c) { return std::isdigit(c) != 0; }))
      name = name.substr(0, dot);
  }
  const auto &names = base.engine_names();
  return std::find(names.begin(), names.end(), name) != names.end();
}

std::optional<std::string> refusal(const ModelBase &base, const std::string &family, const std::string &engine,
                                   const std::string *variant) {
  const CompatEntry *e = compat_entry(base.compat(), family, engine, variant);
  if (e != nullptr && e->status == "never") return has_text(e->reason) ? *e->reason : "not offered on this engine";
  return std::nullopt;
}

std::optional<std::string> tensorrt_precision(const ModelBase &base, const std::string &family,
                                              const std::string *variant, const std::string &gpu_arch) {
  const std::optional<std::string> verified = table_precision(tensorrt_table(base), family, variant);
  if (!verified) return std::nullopt;
  const CompatEntry *e = compat_entry(base.compat(), family, "tensorrt", variant);
  if (e == nullptr || e->precision != verified) return verified;
  return precision_on_gpu(*e, gpu_arch);
}

namespace {
// The precision of an entry's rule for `key` (a device, a GPU family) where it lists the size,
// else the entry's own.
std::string ruled_precision(const ModelBase &base, const std::string &family, const std::string *variant,
                            const std::string &engine, std::map<std::string, DevicePrecision> CompatEntry::*rules,
                            const std::optional<std::string> &key, std::optional<Size> input_size) {
  const CompatEntry *e = compat_entry(base.compat(), family, engine, variant);
  if (e == nullptr || e->status != "offered") return "fp32";
  const std::string base_precision = has_text(e->precision) ? *e->precision : "fp32";
  if (!key) return base_precision;
  auto rule = (e->*rules).find(*key);
  if (rule == (e->*rules).end()) return base_precision;
  if (!input_size && variant != nullptr) input_size = base.variant_size(family, *variant);
  if (!input_size) return base_precision;
  const std::string size = size_text(*input_size);
  const auto &sizes = rule->second.sizes;
  return std::find(sizes.begin(), sizes.end(), size) != sizes.end() ? rule->second.precision : base_precision;
}
}  // namespace

std::string mnn_precision(const ModelBase &base, const std::string &family, const std::string *variant,
                          const std::optional<std::string> &device, std::optional<Size> input_size) {
  return ruled_precision(base, family, variant, "mnn", &CompatEntry::precision_by_device, device, input_size);
}

std::string litert_precision(const ModelBase &base, const std::string &family, const std::string *variant,
                             const std::optional<std::string> &gpu, std::optional<Size> input_size) {
  return ruled_precision(base, family, variant, "litert-gpu", &CompatEntry::precision_by_gpu, gpu, input_size);
}

Support model_support(const ModelBase &base, const std::string &family, const std::string *variant,
                      const std::string &engine_in, std::optional<Size> input_size,
                      const std::optional<std::string> &platform, const std::string &gpu_arch) {
  Support s;
  std::string engine = engine_in;
  if (!engine.empty()) {
    // One spelling for every lookup (engines.json slug_about).
    const std::optional<std::string> canonical = canonical_engine_slug(base, engine);
    if (!canonical || !engine_known(base, *canonical)) {
      s.ok = false;
      s.code = "unknown_engine";
      s.reason = "'" + engine + "' is not an engine of this SDK (describe_engines() lists them)";
      if (engine == "mnn-cpu") s.reason += " - renamed to 'mnn' in 0.3.0";  // the name before 0.3.0: a hint, no alias
      s.verified = false;
      return s;
    }
    engine = *canonical;
  }
  const std::string kind = engine_kind(engine);
  if (kind == "tensorrt") {
    s.precision = tensorrt_precision(base, family, variant, gpu_arch);
  } else {
    const CompatEntry *e = engine.empty() ? nullptr : compat_entry(base.compat(), family, engine, variant);
    if (e != nullptr && e->status == "offered" && has_text(e->precision)) s.precision = e->precision;
    if (s.precision && kind == "mnn") s.precision = mnn_precision(base, family, variant, platform, input_size);
  }
  Refusal refused;
  if (!family.empty() && !engine.empty())
    refused = refusal_of(base, family, variant, engine, input_size, s.precision, platform);
  if (!engine.empty() &&
      (base.verified_per_family(kind) || base.verified_per_family_engine(engine.substr(0, engine.find('.'))))) {
    // an entry that limits without verifying ("verified": false) leaves the family unverified
    const CompatEntry *v = compat_entry(base.compat(), family, engine, variant);
    s.verified = v != nullptr && v->verified;
  }
  // a precision verified on other GPU archs only (compat.json verified_on)
  if (kind == "tensorrt" && !refused && below(lower(tail_of(engine)), s.precision)) s.verified = false;
  // model_base.min_input: the floor of the entry that decides the model on the engine
  if (!family.empty() && !engine.empty())
    if (const CompatEntry *e = compat_entry(base.compat(), family, engine, variant); e != nullptr && has_text(e->min_input))
      s.min_input = parse_size(*e->min_input);
  if (refused) {
    s.ok = false;
    s.code = refused->first;
    s.reason = refused->second;
  }
  return s;
}

size_t priority_rank(const std::vector<std::string> &order, const std::string &slug) {
  const std::string kind = engine_kind(slug);
  const std::string tail = lower(tail_of(slug));
  const std::string base_tail = tail.substr(0, tail.find('.'));
  for (size_t i = 0; i < order.size(); i++)
    if (engine_kind(order[i]) == kind && lower(tail_of(order[i])) == base_tail) return i;
  return order.size();
}

std::vector<HostEngine> describe_order(const std::vector<std::string> &order,
                                       const std::vector<std::string> &detected) {
  std::vector<HostEngine> out;
  std::vector<std::string> seen;
  auto is_seen = [&](const std::string &s) { return std::find(seen.begin(), seen.end(), s) != seen.end(); };
  // list_engines("detected"): sorted by the rank (stable)
  std::vector<std::string> sorted = detected;
  std::stable_sort(sorted.begin(), sorted.end(), [&](const std::string &a, const std::string &b) {
    return priority_rank(order, a) < priority_rank(order, b);
  });
  for (const auto &slug : order) {
    bool any = false;
    for (const auto &s : sorted) {
      if (priority_rank(order, s) != priority_rank(order, slug) || is_seen(s)) continue;
      out.push_back({s, true});
      seen.push_back(s);
      any = true;
    }
    if (!any) out.push_back({slug, false});
  }
  for (const auto &s : sorted)
    if (!is_seen(s)) {
      out.push_back({s, true});
      seen.push_back(s);
    }
  return out;
}

const InstallRoute *install_route(const ModelBase &base, const std::vector<InstallRoute> &routes,
                                  const std::vector<std::string> &explicit_only, const std::string &family,
                                  const std::string &variant, std::optional<Size> input_size,
                                  const std::optional<std::string> &platform, const std::string &gpu_arch) {
  const InstallRoute *best = nullptr;
  for (const auto &r : routes) {
    if (best != nullptr && (r.cost > best->cost || (r.cost == best->cost && r.name >= best->name))) continue;
    for (const auto &e : r.engines) {
      if (std::find(explicit_only.begin(), explicit_only.end(), e) != explicit_only.end()) continue;
      const Support s = model_support(base, family, &variant, e, input_size, platform, gpu_arch);
      if (s.ok && s.verified) {
        best = &r;
        break;
      }
    }
  }
  return best;
}

Choice default_engine(const ModelBase &base, const std::vector<HostEngine> &engines,
                      const std::vector<std::string> &explicit_only, const std::string &family,
                      const std::string &variant, std::optional<Size> input_size,
                      const std::optional<std::string> &platform, const std::string &gpu_arch,
                      const std::vector<InstallRoute> &routes) {
  Choice c;
  std::vector<std::string> candidates;
  for (const auto &e : engines) {
    const std::string head = e.slug.substr(0, e.slug.find('.'));
    if (e.available && std::find(explicit_only.begin(), explicit_only.end(), head) == explicit_only.end())
      candidates.push_back(e.slug);
  }
  if (const std::optional<Size> runs = input_size ? input_size : base.variant_size(family, variant)) {
    const std::string first = base.first_engine(family, *runs);
    if (!first.empty() && std::any_of(engines.begin(), engines.end(),
                                      [&](const HostEngine &e) { return e.available && e.slug == first; })) {
      candidates.erase(std::remove(candidates.begin(), candidates.end(), first), candidates.end());
      candidates.insert(candidates.begin(), first);
    }
  }
  if (candidates.empty()) {
    // The engines installed here that this host refuses (no NVIDIA driver, a driver older than
    // the CUDA line, a device node it cannot open): their reasons (F-cloud-06; the reference's
    // factory._default_engine).
    std::string why;
    for (const auto &e : engines) {
      const std::string head = e.slug.substr(0, e.slug.find('.'));
      // "<runtime> is installed but does not offer <engine> on this host": the build lacks it,
      // no host refusal (the reference's words; it lists no such engine either)
      if (e.installed && !e.available && !e.hidden && !e.reason.empty() &&
          e.reason.find("is installed but does not offer") == std::string::npos &&
          std::find(explicit_only.begin(), explicit_only.end(), head) == explicit_only.end()) {
        c.refused.emplace_back(e.slug, e.reason);
        why += (why.empty() ? "" : "; ") + e.slug + ": " + e.reason;
      }
    }
    c.code = "unavailable";
    c.message = why.empty() ? "no inference engine is installed for the neural model '" + family + "'"
                            : "no installed inference engine runs here for the neural model '" + family + "' (" + why + ")";
    if (const InstallRoute *r =
            install_route(base, routes, explicit_only, family, variant, input_size, platform, gpu_arch)) {
      c.install = r->command;
      c.message += "; install one: " + r->command;
    }
    return c;
  }
  std::string refused;
  for (const auto &slug : candidates) {
    const Support s = model_support(base, family, &variant, slug, input_size, platform, gpu_arch);
    if (s.ok && s.verified) {
      c.engine = slug;
      return c;
    }
    refused += (refused.empty() ? "" : "; ") + slug + ": " + (s.reason.empty() ? "not verified for this model" : s.reason);
  }
  c.code = "model_not_offered";
  c.message = family + "/" + variant + " is not offered on any installed engine (" + refused + ")";
  return c;
}

}  // namespace depz::models
