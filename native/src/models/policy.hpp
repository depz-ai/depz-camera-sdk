// SPDX-License-Identifier: Apache-2.0
//
// Which model may run on which engine: the compatibility rule (the reference's
// inference/_compat_rule.py: which contracts/models/compat.json entry decides a
// model on an engine, the entries passed in) and the policy on it
// (engines/model_policy.py: model_support - the refusal codes, the precision,
// whether it is verified - and the engine rule without an engine,
// factory._default_engine). Open, as the reference's modules are; the model
// base itself (the data and its lookups) is closed and comes in through
// ModelBase. Pure: no I/O. Internal.
#pragma once

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace depz::models {

// A model input, (H, W) as the reference's; the contracts write it "WxH".
struct Size {
  int h = 0, w = 0;
  bool operator==(const Size &o) const { return h == o.h && w == o.w; }
  bool operator!=(const Size &o) const { return !(*this == o); }
};
// "640x384" -> {384, 640}; nullopt when it is not WxH.
std::optional<Size> parse_size(const std::string &wxh);
// {384, 640} -> "640x384".
std::string size_text(const Size &s);

// One compat.json entry (the keys the rule and the policy read).
struct SizeLimit {
  Size size;
  std::optional<std::string> precision;  // none: any precision
  std::optional<std::string> reason;
};
struct DevicePrecision {
  std::string precision;
  std::vector<std::string> sizes;  // "WxH"
};
struct CompatEntry {
  std::string family, engine, status;
  std::optional<std::string> precision, reason, min_input;
  std::vector<SizeLimit> refused_from;
  // compat.json graph_fusion_off_from: from this size on the engine runs without its provider's graph fusion
  std::optional<Size> graph_fusion_off_from;
  std::map<std::string, DevicePrecision> precision_by_device;
  std::map<std::string, DevicePrecision> precision_by_gpu;  // litert-gpu: by the GPU's model ("mali-g610")
  bool verified = true;  // compat.json "verified": false - limits without verifying the family
  // compat.json verified_on: the GPU archs ("sm_120") `precision` is verified on (empty: every
  // arch), and precision_elsewhere: the verified precision on any other arch
  std::vector<std::string> verified_on;
  std::optional<std::string> precision_elsewhere;
  // compat.json runtime_below: the entry speaks only of an engine whose runtime is older than
  // this version (runtime_applies); none: of every runtime
  std::optional<std::string> runtime_below;
};

// _compat_rule.runtime_applies: an entry with runtime_below applies only when
// `runtime_version` (the engine's runtime, describe_engines' runtime_version) is known and
// below it ("1.27.0" < "1.28.0"); an unknown version ("", no leading number) is not below it.
// An entry without runtime_below always applies.
bool runtime_applies(const CompatEntry &e, const std::string &runtime_version);

// _compat_rule.precision_on_gpu: the precision `e` is verified in on a GPU of `gpu_arch`
// ("sm_86"; "": not known) - its precision where verified_on is empty or names the arch,
// else its precision_elsewhere.
std::optional<std::string> precision_on_gpu(const CompatEntry &e, const std::string &gpu_arch);

// _compat_rule.runtime_asked: whether the engine's runtime version can change the entry that
// decides `family` (/ `variant`) on `engine_slug`: an entry with runtime_below speaks of that
// engine and of that family. Reading the version looks for the engine's files, so it is read
// only then.
bool runtime_asked(const std::vector<CompatEntry> &entries, const std::string &family,
                   const std::string &engine_slug, const std::string *variant);

// _compat_rule.engine_matches: "tensorrt" matches "tensorrt-fp16", "openvino-NPU"
// matches "openvino-NPU.0", "rknn" matches "rknn-npu".
bool engine_matches(const std::string &pattern, const std::string &engine_slug);
// _compat_rule.compat_entry: the most specific of family/variant, family, "*" (the
// first of equal ones), skipping a "never" entry with a precision and one with runtime_below
// (the runtime unknown: runtime_version None; a RuntimeView keeps the entries that apply to its
// host's runtimes, without runtime_below); nullptr when none speaks of the engine (or
// engine_slug is empty). variant nullptr: none.
const CompatEntry *compat_entry(const std::vector<CompatEntry> &entries, const std::string &family,
                                const std::string &engine_slug, const std::string *variant);

// A prebuilt file's accuracy measured on a board (artifacts.json accuracy_device):
// mean_px and gt1px_pct as the reference prints them.
struct BoardMeasure {
  std::string board, date, mean_px, gt1px_pct;
  bool within_tolerance = true;
};

// The model base: the closed lookups the policy reads (inference/model_base.py).
class ModelBase {
 public:
  virtual ~ModelBase() = default;
  virtual const std::vector<CompatEntry> &compat() const = 0;
  // engines.json: the engine kind needs a decision per family (TensorRT, MNN).
  virtual bool verified_per_family(const std::string &kind) const = 0;
  // engines.json verified_per_family_engines: an engine nobody measured (CoreML, DirectML,
  // MIGraphX, QNN) needs one too; the slug without an OpenVINO device number.
  virtual bool verified_per_family_engine(const std::string &engine) const = 0;
  // engines.json: the kind's tail_case ("upper": OpenVINO's devices; else "lower"), nullopt
  // for a kind it does not know.
  virtual std::optional<std::string> tail_case(const std::string &kind) const = 0;
  // engines.json order, order_arm, explicit_only and hidden: the engines of the SDK.
  virtual const std::vector<std::string> &engine_names() const = 0;
  // engines.json files "artifacts": the engine runs only files DEPZ built (the Rockchip NPU, MNN).
  virtual bool runs_artifacts(const std::string &engine) const = 0;
  // model_base.family_neural: the catalog family is a network; nullopt for one it does not know.
  virtual std::optional<bool> family_neural(const std::string &family) const = 0;
  // model_base.has_engine_artifact: artifacts.json has a file of the family for the engine's
  // kind on platform "any" (MNN).
  virtual bool has_engine_artifact(const std::string &family, const std::string &engine) const = 0;
  // The variant's own input, nullopt when the family or the variant is unknown or pins none.
  virtual std::optional<Size> variant_size(const std::string &family, const std::string &variant) const = 0;
  // model_base.prebuilt_sizes: the sizes a prebuilt file offered on the platform runs on the
  // engine (a prebuilt-list engine: rknn-npu on the board's platform, litert-gpu on "any"),
  // smallest first.
  virtual std::vector<Size> prebuilt_sizes(const std::string &family, const std::optional<std::string> &platform,
                                           const std::string &engine) const = 0;
  // model_base.board_accuracy, of the files of an engine kind (rknn, litert).
  virtual std::optional<BoardMeasure> board_accuracy(const std::string &family,
                                                     const std::optional<std::string> &platform,
                                                     const Size &size, const std::string &engine_kind) const = 0;
  // model_base.rknn_cpu_ops: the operator types the prebuilt file of the size runs on the board's
  // CPU, by count (artifacts.json cpu_ops); empty when all run on the NPU or there is no file.
  virtual std::vector<std::pair<std::string, int64_t>> rknn_cpu_ops(const std::string &family,
                                                                    const std::optional<std::string> &platform,
                                                                    const Size &size) const = 0;
  // model_base.first_engine: the engine the family runs on at the size on this host when nobody names
  // one, before the order (devices.json apple); "": the order alone decides (the base knows no host).
  virtual std::string first_engine(const std::string &family, const Size &size) const {
    (void)family, (void)size;
    return {};
  }
  virtual std::string first_engine_on(const std::string &device, const std::string &family, const Size &size) const {
    (void)device, (void)family, (void)size;
    return {};
  }
};

// "tensorrt-fp16" -> "tensorrt" (lower case); "" for "".
std::string engine_kind(const std::string &engine_slug);
// model_base.canonical_engine_slug (engines.json slug_about): the kind in lower case, the
// tail in its kind's tail_case ("openvino-npu" -> "openvino-NPU"), a bare kind in lower case
// ("MNN" -> "mnn"); nullopt when it is not "<kind>" or "<kind>-<tail>" of a kind the model base knows.
std::optional<std::string> canonical_engine_slug(const ModelBase &base, const std::string &engine_slug);
// model_base.engine_known: a canonical slug is one of engine_names(), an OpenVINO device
// number allowed after the name ("openvino-GPU.1").
bool engine_known(const ModelBase &base, const std::string &canonical_slug);

// model_base.refusal: why the family must never run on the engine (a "never" entry).
std::optional<std::string> refusal(const ModelBase &base, const std::string &family, const std::string &engine,
                                   const std::string *variant);
// model_policy.tensorrt_precision on a GPU of `gpu_arch` ("sm_86"; "": none known, as
// model_base.gpu_arch).
std::optional<std::string> tensorrt_precision(const ModelBase &base, const std::string &family,
                                              const std::string *variant, const std::string &gpu_arch);
// model_base.litert_precision: what litert-gpu runs the family in on the GPU model `gpu`.
std::string litert_precision(const ModelBase &base, const std::string &family, const std::string *variant,
                             const std::optional<std::string> &gpu, std::optional<Size> input_size);

// factory._mnn_precision on the board's processor `device`.
std::string mnn_precision(const ModelBase &base, const std::string &family, const std::string *variant,
                          const std::optional<std::string> &device, std::optional<Size> input_size);

// The runtime version each engine of a host runs on, by its slug ("onnx-cuda" -> "1.26.0":
// describe_engines' runtime_version); an engine not in it: unknown.
using RuntimeVersions = std::map<std::string, std::string>;

// The model base as a host whose engines run on `runtimes` sees it (model_base.compat_entry with
// model_base.engine_runtime_version): compat() without the entries runtime_applies refuses for
// their engine's runtime - the version of the slug the entry names. An entry with runtime_below
// names a whole engine slug, never a pattern (scripts/export_contracts.py refuses one;
// test_model_tolerance checks it), so the entry's slug is the engine asked, whose runtime the
// reference reads. An entry that applies is kept without runtime_below (compat_entry skips one
// with it: the base itself is a host whose runtimes are unknown). Every other lookup is the
// base's. Holds a reference to `base`.
class RuntimeView final : public ModelBase {
 public:
  // device: the system's name of the host's Apple device ("iPad17,2"), "" elsewhere (first_engine)
  RuntimeView(const ModelBase &base, const RuntimeVersions &runtimes, std::string device = {});
  const std::vector<CompatEntry> &compat() const override { return entries_; }
  bool verified_per_family(const std::string &kind) const override { return base_.verified_per_family(kind); }
  bool verified_per_family_engine(const std::string &engine) const override {
    return base_.verified_per_family_engine(engine);
  }
  std::optional<std::string> tail_case(const std::string &kind) const override { return base_.tail_case(kind); }
  const std::vector<std::string> &engine_names() const override { return base_.engine_names(); }
  bool runs_artifacts(const std::string &engine) const override { return base_.runs_artifacts(engine); }
  std::optional<bool> family_neural(const std::string &family) const override { return base_.family_neural(family); }
  bool has_engine_artifact(const std::string &family, const std::string &engine) const override {
    return base_.has_engine_artifact(family, engine);
  }
  std::optional<Size> variant_size(const std::string &family, const std::string &variant) const override {
    return base_.variant_size(family, variant);
  }
  std::vector<Size> prebuilt_sizes(const std::string &family, const std::optional<std::string> &platform,
                                   const std::string &engine) const override {
    return base_.prebuilt_sizes(family, platform, engine);
  }
  std::optional<BoardMeasure> board_accuracy(const std::string &family, const std::optional<std::string> &platform,
                                             const Size &size, const std::string &engine_kind) const override {
    return base_.board_accuracy(family, platform, size, engine_kind);
  }
  std::vector<std::pair<std::string, int64_t>> rknn_cpu_ops(const std::string &family,
                                                            const std::optional<std::string> &platform,
                                                            const Size &size) const override {
    return base_.rknn_cpu_ops(family, platform, size);
  }
  std::string first_engine(const std::string &family, const Size &size) const override {
    return base_.first_engine_on(device_, family, size);
  }

 private:
  const ModelBase &base_;
  std::vector<CompatEntry> entries_;
  std::string device_;
};

// The answer of model_support (Python ModelSupport).
struct Support {
  bool ok = true;
  std::string code, reason;  // "" when ok
  std::optional<std::string> precision;
  bool verified = true;
  std::optional<Size> min_input;  // the deciding compat entry's min_input (ModelSupport.min_input)
};
// model_policy.model_support(family, variant, engine, input_size) on a board whose
// processor (rknn_platform) is `platform` (nullopt: not a supported Rockchip board), with a
// GPU 0 of `gpu_arch` (model_base.gpu_arch: "sm_86"; "": none the driver answers for).
Support model_support(const ModelBase &base, const std::string &family, const std::string *variant,
                      const std::string &engine, std::optional<Size> input_size,
                      const std::optional<std::string> &platform, const std::string &gpu_arch);

// An engine of the host for the rule: describe_engines' slug, whether available.
struct HostEngine {
  std::string slug;
  bool available = false;
  // describe_engines' installed / hidden / unavailable_reason: an installed engine this host
  // refuses names its reason when no engine is left (default_engine)
  bool installed = false;
  bool hidden = false;
  std::string reason;
  HostEngine() = default;
  HostEngine(std::string s, bool avail, bool inst = false, bool hid = false, std::string why = {})
      : slug(std::move(s)), available(avail), installed(inst), hidden(hid), reason(std::move(why)) {}
};
// registry._priority_rank: the slug's place in `order` (a device number takes its base's
// place: "openvino-GPU.0" is "openvino-GPU"); order.size() for a slug it does not name.
size_t priority_rank(const std::vector<std::string> &order, const std::string &slug);
// registry.describe_engines' list: every engine of `order`, the detected ones in its place
// (available), the others once (not available), detected ones the order does not name last.
std::vector<HostEngine> describe_order(const std::vector<std::string> &order,
                                       const std::vector<std::string> &detected);

// A way to install engines on this host (the native SDK: an engine pack that exists for
// this platform): what to run, the engines it brings, what it costs (bytes downloaded).
struct InstallRoute {
  std::string name;     // "cpu"
  std::string command;  // "depz engines install cpu"
  std::vector<std::string> engines;
  uint64_t cost = 0;
};
// The cheapest route (then the first by name) with an engine, not explicit_only, for which
// model_support is ok and verified; nullptr when none has.
const InstallRoute *install_route(const ModelBase &base, const std::vector<InstallRoute> &routes,
                                  const std::vector<std::string> &explicit_only, const std::string &family,
                                  const std::string &variant, std::optional<Size> input_size,
                                  const std::optional<std::string> &platform, const std::string &gpu_arch);

// factory._default_engine: the first engine available, not explicit_only, for which
// model_support is ok and verified. Failure: code "unavailable" (no engine) or
// "model_not_offered", with the reference's message. With no engine, the native SDK adds
// install_route's command to the message ("...; install one: <command>") and in `install`
// (details "install", as the engine loader's).
struct Choice {
  std::string engine;         // "" on failure
  std::string code, message;  // the failure
  std::string install;        // "unavailable": the command that installs an engine for it, or ""
  // "unavailable": the installed engines this host refuses, slug -> describe_engines' reason
  std::vector<std::pair<std::string, std::string>> refused;
};
Choice default_engine(const ModelBase &base, const std::vector<HostEngine> &engines,
                      const std::vector<std::string> &explicit_only, const std::string &family,
                      const std::string &variant, std::optional<Size> input_size,
                      const std::optional<std::string> &platform, const std::string &gpu_arch,
                      const std::vector<InstallRoute> &routes = {});

}  // namespace depz::models
