// SPDX-License-Identifier: Apache-2.0
//
// Engines: the registry of the program's own engines, the SDK's engines of
// the packs (plugins and their runtimes: engines/loader.hpp), and the
// sessions of either. The SDK's engine implementations are closed plugins
// (libdepz_engine_<kind>, depz-camera-sdk-native-private), loaded at run time.
#include <depz/inference.h>

#include <algorithm>
#include <map>

#include "common/abi.hpp"
#include "common/thread_name.hpp"
#include "engines/errors.hpp"
#include "engines/loader.hpp"
#include "inference/objects.hpp"

using depz::detail::fail;
using depz::detail::guarded;

namespace {

struct Registry {
  std::mutex mutex;
  std::vector<std::shared_ptr<DepzEngine>> engines;  // in registration order
};

Registry &registry() {
  static Registry *r = new Registry();  // never destroyed: sessions may outlive exit order
  return *r;
}

std::shared_ptr<DepzEngine> find_program_engine(const std::string &slug) {
  Registry &r = registry();
  std::lock_guard<std::mutex> lock(r.mutex);
  for (auto &e : r.engines)
    if (e->slug == slug) return e;
  return nullptr;
}

std::string tail_of(const std::string &slug) {
  const size_t dash = slug.find('-');
  return dash == std::string::npos ? std::string() : slug.substr(dash + 1);
}

depz_status pack_engine_info(const depz::engines::EngineState &s, depz_engine_info_t &info) {
  const auto &m = depz::engines::Loader::process().manifest();
  info = depz_engine_info_t{};
  info.struct_size = sizeof info;
  if (depz_status bad = depz::detail::copy_text(info.slug, s.slug, "slug")) return bad;
  if (depz_status bad = depz::detail::copy_text(info.kind, s.kind, "kind")) return bad;
  if (depz_status bad = depz::detail::copy_text(info.device, tail_of(s.slug), "device")) return bad;
  info.installed = s.installed ? 1 : 0;
  info.usable = s.usable;
  info.available = (s.installed && s.usable != 0 && s.reason.empty()) ? 1 : 0;
  info.unavailable_code = info.available ? DEPZ_OK : DEPZ_E_UNAVAILABLE;
  depz::detail::copy_message(info.unavailable_reason, info.available ? std::string() : s.reason);
  if (depz_status bad = depz::detail::copy_text(info.runtime_version, s.runtime_version, "runtime_version")) return bad;
  info.untested = s.untested ? 1 : 0;
  // a TensorRT engine its slug's precision, any other its kind's (the reference's _precisions)
  if (depz_status bad = depz::detail::copy_text(info.precisions, m.precisions_of(s.kind, s.slug), "precisions"))
    return bad;
  std::string opts;  // engines.json options of its kind (EngineInfo.options): "cpus,num_threads" for mnn
  if (auto it = m.options.find(s.kind); it != m.options.end())
    for (const auto &o : it->second) opts += (opts.empty() ? "" : ",") + o;
  if (depz_status bad = depz::detail::copy_text(info.options, opts, "options")) return bad;
  // the engine's, not the device's: "onnx-azure.0" is onnx-azure (EngineInfo's rule)
  info.explicit_only = m.is_explicit_only(s.slug) ? 1 : 0;
  // hidden: the contract's list, and an engine that cannot exist on this platform
  // (engine_platform_unoffered, said by the loader) when it is not available
  info.hidden = (m.is_hidden(s.slug) || (!info.available && s.details.is_object() &&
                                         s.details.value("engine_platform_unoffered", false)))
                    ? 1 : 0;
  info.engine_class = m.class_of(s.slug);  // engines.json engine_class (EngineInfo.engine_class)
  return DEPZ_OK;
}

depz_status program_engine_info(const DepzEngine &e, depz_engine_info_t &info) {
  info = depz_engine_info_t{};
  info.struct_size = sizeof info;
  if (depz_status bad = depz::detail::copy_text(info.slug, e.slug, "slug")) return bad;
  if (depz_status bad = depz::detail::copy_text(info.kind, e.kind, "kind")) return bad;
  if (depz_status bad = depz::detail::copy_text(info.device, "", "device")) return bad;
  info.available = (e.vt.is_available == nullptr || e.vt.is_available(e.vt.user)) ? 1 : 0;
  info.unavailable_code = info.available ? DEPZ_OK : DEPZ_E_UNAVAILABLE;
  if (depz_status bad = depz::detail::copy_text(info.precisions, e.precisions, "precisions")) return bad;
  info.explicit_only = 0;
  info.hidden = 0;  // a program's engine is offered
  // the contract's class of its slug: "cpu" unless it names it (the reference's classify_engine)
  info.engine_class = depz::engines::Loader::process().manifest().class_of(e.slug);
  info.installed = 1;
  info.usable = info.available;
  depz::detail::copy_message(info.unavailable_reason, info.available ? "" : "the engine says it cannot run on this host");
  return DEPZ_OK;
}

size_t element_size(depz_tensor_type t) {
  switch (t) {
    case DEPZ_TENSOR_F32: case DEPZ_TENSOR_I32: return 4;
    case DEPZ_TENSOR_F16: return 2;
    case DEPZ_TENSOR_U8: return 1;
    case DEPZ_TENSOR_I64: return 8;
    default: return 0;
  }
}

// The bytes of a dense tensor of t's type, rank and shape; false (the thread's last error
// set) for a type, rank or dimension the C ABI does not have, or a size past memory.
bool dense_bytes(const depz_tensor_t &t, size_t *bytes) {
  const size_t es = element_size(t.type);
  if (es == 0) {
    fail(DEPZ_E_INVALID_ARGUMENT, "an output of a type that is no DEPZ_TENSOR_*",
         "{\"type\": " + std::to_string(t.type) + "}");
    return false;
  }
  if (t.rank < 0 || t.rank > 8) {
    fail(DEPZ_E_INVALID_ARGUMENT, "an output of a rank outside 0..8", "{\"rank\": " + std::to_string(t.rank) + "}");
    return false;
  }
  size_t n = es;
  for (int32_t d = 0; d < t.rank; d++) {
    if (t.shape[d] < 0) {
      fail(DEPZ_E_INVALID_ARGUMENT, "an output with a negative dimension (a run's shape is known)");
      return false;
    }
    const auto dim = static_cast<uint64_t>(t.shape[d]);
    if (dim != 0 && n > (SIZE_MAX >> 1) / dim) {
      fail(DEPZ_E_INVALID_ARGUMENT, "an output larger than memory");
      return false;
    }
    n *= static_cast<size_t>(dim);
  }
  *bytes = n;
  return true;
}

// Whether the caller's tensors are of shapes whose bytes a size can hold, before any engine
// multiplies them: a product that wrapped would pass its check against size_bytes. The rest
// (type, rank, negative dimensions, size_bytes) is the engine's to refuse.
depz_status check_sizes(const depz_tensor_t *t, size_t n, const char *which) {
  for (size_t i = 0; i < n; i++) {
    if (t[i].rank < 0 || t[i].rank > 8) continue;
    const int64_t *end = t[i].shape + t[i].rank;
    if (std::any_of(t[i].shape, end, [](int64_t d) { return d <= 0; })) continue;
    uint64_t bytes = std::max<size_t>(element_size(t[i].type), 1);
    for (const int64_t *d = t[i].shape; d != end; d++) {
      if (bytes > (SIZE_MAX >> 1) / static_cast<uint64_t>(*d))
        return fail(DEPZ_E_INVALID_ARGUMENT, "a tensor larger than memory",
                    "{\"" + std::string(which) + "\": " + std::to_string(i) + "}");
      bytes *= static_cast<uint64_t>(*d);
    }
  }
  return DEPZ_OK;
}

// The outputs a session's engine lists (none: 0).
depz_status output_count(const depz_engine_session &s, size_t *n) {
  *n = 0;
  if (s.engine->vt.output_count == nullptr) return DEPZ_OK;
  return depz::detail::call_count("engine.output_count", n, [&] { return s.engine->vt.output_count(s.session); });
}

// The code of the thread's last error (set by a failed alloc_output); internal when none is.
depz_status last_code() {
  depz_error_t e{};
  e.struct_size = sizeof e;
  depz_last_error(&e);
  return e.code != DEPZ_OK ? e.code : DEPZ_E_INTERNAL;
}

// What depz_engine_session_run_outputs hands an engine's run_outputs as alloc_user.
struct OutputSink {
  depz_engine_outputs *outputs;
  size_t expected;  // the session's output_count
};

// depz_output_alloc_fn: output i's buffer, in order, once each.
void *alloc_output(void *alloc_user, size_t i, const depz_tensor_t *output) noexcept {
  try {
    auto &sink = *static_cast<OutputSink *>(alloc_user);
    auto &o = *sink.outputs;
    if (output == nullptr) {
      depz::detail::null_argument("output");
      return nullptr;
    }
    if (i != o.tensors.size() || i >= sink.expected) {
      fail(DEPZ_E_INVALID_ARGUMENT, "an engine asked for an output's buffer out of order, twice or past its outputs",
           "{\"output\": " + std::to_string(i) + ", \"next\": " + std::to_string(o.tensors.size()) +
               ", \"outputs\": " + std::to_string(sink.expected) + "}");
      return nullptr;
    }
    size_t bytes = 0;
    if (!dense_bytes(*output, &bytes)) return nullptr;
    depz_tensor_t t{};
    t.struct_size = sizeof t;
    t.type = output->type;
    t.rank = output->rank;
    for (int32_t d = 0; d < t.rank; d++) t.shape[d] = output->shape[d];
    std::unique_ptr<std::byte[]> buffer(new std::byte[std::max<size_t>(bytes, 1)]);
    t.data = buffer.get();
    o.buffers.push_back(std::move(buffer));
    t.size_bytes = bytes;
    o.tensors.push_back(t);
    return t.data;
  } catch (const std::bad_alloc &) {
    fail(DEPZ_E_INTERNAL, "out of memory for an output");
    return nullptr;
  } catch (...) {
    fail(DEPZ_E_INTERNAL, "an output's buffer could not be made");
    return nullptr;
  }
}

// The declared outputs of an engine without run_outputs, as tensors of the library's memory;
// an output with a free dimension: not_implemented (the engine runs into caller buffers only).
depz_status static_outputs(const depz_engine_session &s, depz_engine_outputs &o) {
  const auto &vt = s.engine->vt;
  size_t n = 0;
  if (depz_status st = output_count(s, &n)) return st;
  if (n == 0 || vt.output_at == nullptr)
    return fail(DEPZ_E_NOT_IMPLEMENTED, "the engine lists no outputs and has no run_outputs",
                "{\"engine\": " + depz::detail::json_string(s.engine->slug) + "}");
  OutputSink sink{&o, n};
  for (size_t i = 0; i < n; i++) {
    depz_tensor_t t{};
    t.struct_size = sizeof t;
    if (depz_status st = depz::detail::call_extension("engine.output_at", [&] { return vt.output_at(s.session, i, &t); }))
      return st;
    bool known = t.rank > 0;
    for (int32_t d = 0; known && d < t.rank && d < 8; d++) known = t.shape[d] >= 0;
    if (!known)
      return fail(DEPZ_E_NOT_IMPLEMENTED,
                  "an output whose shape the engine learns at a run, and the engine has no run_outputs",
                  "{\"engine\": " + depz::detail::json_string(s.engine->slug) + ", \"output\": " + std::to_string(i) + "}");
    if (alloc_output(&sink, i, &t) == nullptr) return last_code();
  }
  return DEPZ_OK;
}

}  // namespace

extern "C" {

DEPZ_INFERENCE_API depz_status depz_engine_register(const depz_engine_vtable_t *vt) {
  return guarded([&]() -> depz_status {
    if (vt == nullptr) return depz::detail::null_argument("vt");
    if (vt->struct_size < sizeof(uint32_t)) return fail(DEPZ_E_UNSUPPORTED_VERSION, "vt->struct_size is not set");
    depz_engine_vtable_t v = depz::detail::read_vtable(vt);
    if (v.slug == nullptr || *v.slug == '\0') return fail(DEPZ_E_INVALID_ARGUMENT, "an engine needs a slug");
    if ((v.open == nullptr && v.open_with_options == nullptr) || v.run == nullptr || v.close == nullptr)
      return fail(DEPZ_E_INVALID_ARGUMENT, "an engine needs open, run and close");
    if ((v.bind == nullptr) != (v.run_bound == nullptr))
      return fail(DEPZ_E_INVALID_ARGUMENT, "an engine has both bind and run_bound, or neither");
    if (depz::engines::Loader::process().is_sdk_engine(v.slug))
      return fail(DEPZ_E_INVALID_ARGUMENT, "the slug of one of the SDK's engines",
                  "{\"engine\": " + depz::detail::json_string(v.slug) + "}");
    auto e = std::make_shared<DepzEngine>();
    e->slug = v.slug;
    e->kind = depz::detail::text_or(v.kind, "custom");
    e->precisions = depz::detail::text_or(v.precisions, "fp32");
    v.slug = e->slug.c_str();
    v.kind = e->kind.c_str();
    v.precisions = e->precisions.c_str();
    Registry &r = registry();
    std::lock_guard<std::mutex> lock(r.mutex);
    for (auto &other : r.engines) {
      if (other->slug == e->slug)
        return fail(DEPZ_E_INVALID_ARGUMENT, "an engine of this slug is registered",
                    "{\"engine\": " + depz::detail::json_string(e->slug) + "}");
    }
    e->vt = v;  // from here on e owns user: its last reference calls release
    r.engines.push_back(std::move(e));
    return DEPZ_OK;
  });
}

DEPZ_INFERENCE_API depz_status depz_engine_unregister(const char *slug) {
  return guarded([&]() -> depz_status {
    if (slug == nullptr) return depz::detail::null_argument("slug");
    std::shared_ptr<DepzEngine> gone;
    {
      Registry &r = registry();
      std::lock_guard<std::mutex> lock(r.mutex);
      auto it = std::find_if(r.engines.begin(), r.engines.end(), [&](auto &e) { return e->slug == slug; });
      if (it == r.engines.end())
        return fail(DEPZ_E_NOT_FOUND, "no engine of this slug", "{\"engine\": " + depz::detail::json_string(slug) + "}");
      gone = *it;
      r.engines.erase(it);
    }
    return DEPZ_OK;  // `gone` releases outside the lock (user's release callback)
  });
}

DEPZ_INFERENCE_API depz_status depz_engine_open_with_options(const char *engine, const char *model_path,
                                                             const char *options_json, depz_engine_session **out) {
  return depz::engines::engines_guarded([&]() -> depz_status {
    if (out == nullptr) return depz::detail::null_argument("out");
    *out = nullptr;
    if (engine == nullptr) return depz::detail::null_argument("engine");
    if (model_path == nullptr) return depz::detail::null_argument("model_path");
    const std::string options = options_json ? options_json : "{}";
    if (!nlohmann::json::accept(options) || !nlohmann::json::parse(options).is_object())
      return fail(DEPZ_E_INVALID_ARGUMENT, "options_json is not a JSON object");
    std::shared_ptr<DepzEngine> e = find_program_engine(engine);
    if (!e && depz::engines::Loader::process().is_sdk_engine(engine)) e = depz::engines::Loader::process().engine(engine);
    // an unknown slug is the caller's argument (the reference's make_engine: invalid_argument;
    // contracts/sdk/error_cases.json make_engine_unknown)
    if (!e)
      return fail(DEPZ_E_INVALID_ARGUMENT, "no engine of this slug", "{\"engine\": " + depz::detail::json_string(engine) + "}");
    if (e->vt.is_available && !e->vt.is_available(e->vt.user))
      return fail(DEPZ_E_UNAVAILABLE, "the engine is not available on this host",
                  "{\"engine\": " + depz::detail::json_string(engine) + "}");
    void *session = nullptr;
    depz_status s;
    // the engine's runtime may start its thread pools here (ONNX Runtime's intra-op, MNN's, a GPU
    // driver's): under the process's name, never one of the library's (common/thread_name.hpp)
    const depz::threads::Neutral neutral;
    if (e->vt.open_with_options) {
      s = depz::detail::call_extension("engine.open_with_options", [&] {
        return e->vt.open_with_options(e->vt.user, model_path, options.c_str(), &session);
      });
    } else {
      if (options != "{}" && nlohmann::json::parse(options).size() > 0)
        return fail(DEPZ_E_INVALID_ARGUMENT, "the engine takes no options",
                    "{\"engine\": " + depz::detail::json_string(engine) + "}");
      s = depz::detail::call_extension("engine.open", [&] { return e->vt.open(e->vt.user, model_path, &session); });
    }
    if (s != DEPZ_OK) return s;
    auto *h = new depz_engine_session();
    h->engine = std::move(e);
    h->session = session;
    if (auto opts = nlohmann::json::parse(options); opts.contains("precision") && opts["precision"].is_string())
      h->precision_option = opts["precision"].get<std::string>();
    const int32_t n = h->engine->vt.parallel_runs ? h->engine->vt.parallel_runs(session) : 1;
    for (int32_t i = 0; i < std::max<int32_t>(1, n); i++) h->slots.push_back(std::make_unique<DepzSlot>());
    *out = h;
    return DEPZ_OK;
  });
}

DEPZ_INFERENCE_API depz_status depz_engine_open(const char *engine, const char *model_path,
                                                depz_engine_session **out) {
  return depz_engine_open_with_options(engine, model_path, nullptr, out);
}

DEPZ_INFERENCE_API depz_status depz_engine_session_running_info(const depz_engine_session *s,
                                                                depz_running_engine_info_t *out) {
  return guarded([&]() -> depz_status {
    if (s == nullptr) return depz::detail::null_argument("s");
    if (depz_status bad = depz::detail::check_out(out)) return bad;
    depz_running_engine_info_t v{};
    v.struct_size = sizeof v;
    v.has_engine = 1;
    if (depz_status bad = depz::detail::copy_text(v.slug, s->engine->slug, "slug")) return bad;
    v.fp32_layers = v.total_layers = v.opt_level = -1;
    // InferenceEngine.engine_info's default: the engine's pool (parallel_runs); an engine's own
    // running_info may say otherwise
    v.max_concurrent_runs = s->slots.empty() ? 1 : static_cast<int32_t>(s->slots.size());
    if (s->engine->vt.running_info == nullptr) {
      // InferenceEngine.engine_info's default
      if (depz_status bad = depz::detail::copy_text(v.precision, s->precision_option, "precision")) return bad;
    } else {
      const depz_status st = depz::detail::call_extension(
          "engine.running_info", [&] { return s->engine->vt.running_info(s->session, &v); });
      if (st != DEPZ_OK) return st;
      v.struct_size = sizeof v;
    }
    depz::detail::write_out(out, v);
    return DEPZ_OK;
  });
}

DEPZ_INFERENCE_API depz_status depz_engine_session_input_count(const depz_engine_session *s, size_t *n) {
  return depz::detail::guarded([&]() -> depz_status {
    if (s == nullptr) return depz::detail::null_argument("s");
    if (n == nullptr) return depz::detail::null_argument("n");
    *n = 0;
    if (s->engine->vt.input_count == nullptr) return DEPZ_OK;
    return depz::detail::call_count("engine.input_count", n, [&] { return s->engine->vt.input_count(s->session); });
  });
}

DEPZ_INFERENCE_API depz_status depz_engine_session_input(const depz_engine_session *s, size_t i,
                                                         depz_tensor_t *out) {
  return guarded([&]() -> depz_status {
    if (s == nullptr) return depz::detail::null_argument("s");
    if (depz_status bad = depz::detail::check_out(out)) return bad;
    if (s->engine->vt.input_at == nullptr) return fail(DEPZ_E_INVALID_ARGUMENT, "the engine lists no inputs");
    depz_tensor_t v{};
    v.struct_size = sizeof v;
    depz_status st = depz::detail::call_extension("engine.input_at", [&] { return s->engine->vt.input_at(s->session, i, &v); });
    if (st != DEPZ_OK) return st;
    v.data = nullptr;
    v.size_bytes = 0;
    depz::detail::write_out(out, v);
    return DEPZ_OK;
  });
}

DEPZ_INFERENCE_API depz_status depz_engine_session_output_count(const depz_engine_session *s, size_t *n) {
  return depz::detail::guarded([&]() -> depz_status {
    if (s == nullptr) return depz::detail::null_argument("s");
    if (n == nullptr) return depz::detail::null_argument("n");
    return output_count(*s, n);
  });
}

DEPZ_INFERENCE_API depz_status depz_engine_session_output(const depz_engine_session *s, size_t i,
                                                          depz_tensor_t *out) {
  return guarded([&]() -> depz_status {
    if (s == nullptr) return depz::detail::null_argument("s");
    if (depz_status bad = depz::detail::check_out(out)) return bad;
    if (s->engine->vt.output_at == nullptr) return fail(DEPZ_E_INVALID_ARGUMENT, "the engine lists no outputs");
    depz_tensor_t v{};
    v.struct_size = sizeof v;
    depz_status st =
        depz::detail::call_extension("engine.output_at", [&] { return s->engine->vt.output_at(s->session, i, &v); });
    if (st != DEPZ_OK) return st;
    v.data = nullptr;
    v.size_bytes = 0;
    depz::detail::write_out(out, v);
    return DEPZ_OK;
  });
}

DEPZ_INFERENCE_API depz_status depz_engine_session_run_outputs(depz_engine_session *s, const depz_tensor_t *inputs,
                                                               size_t n_inputs, depz_engine_outputs **out) {
  return guarded([&]() -> depz_status {
    if (out == nullptr) return depz::detail::null_argument("out");
    *out = nullptr;
    if (s == nullptr) return depz::detail::null_argument("s");
    if (n_inputs > 0 && inputs == nullptr) return depz::detail::null_argument("inputs");
    if (depz_status st = check_sizes(inputs, n_inputs, "input")) return st;
    auto o = std::make_unique<depz_engine_outputs>();
    const auto &vt = s->engine->vt;
    if (vt.run_outputs) {
      size_t n = 0;
      if (depz_status st = output_count(*s, &n)) return st;
      OutputSink sink{o.get(), n};
      const depz::threads::Neutral neutral;  // a pool started or grown at a run (TBB's, a slot's session)
      const depz_status st = depz::detail::call_extension(
          "engine.run_outputs", [&] { return vt.run_outputs(s->session, inputs, n_inputs, alloc_output, &sink); });
      if (st != DEPZ_OK) return st;
      if (o->tensors.size() != n)
        return fail(DEPZ_E_INTERNAL, "the engine's run gave another number of outputs than it lists",
                    "{\"engine\": " + depz::detail::json_string(s->engine->slug) + ", \"outputs\": " +
                        std::to_string(n) + ", \"given\": " + std::to_string(o->tensors.size()) + "}");
    } else {
      if (depz_status st = static_outputs(*s, *o)) return st;
      const depz::threads::Neutral neutral;
      const depz_status st = depz::detail::call_extension("engine.run", [&] {
        return vt.run(s->session, inputs, n_inputs, o->tensors.data(), o->tensors.size());
      });
      if (st != DEPZ_OK) return st;
    }
    *out = o.release();
    return DEPZ_OK;
  });
}

DEPZ_INFERENCE_API depz_status depz_engine_outputs_count(const depz_engine_outputs *o, size_t *n) {
  return guarded([&]() -> depz_status {
    if (o == nullptr) return depz::detail::null_argument("o");
    if (n == nullptr) return depz::detail::null_argument("n");
    *n = o->tensors.size();
    return DEPZ_OK;
  });
}

DEPZ_INFERENCE_API depz_status depz_engine_outputs_at(const depz_engine_outputs *o, size_t i, depz_tensor_t *out) {
  return guarded([&]() -> depz_status {
    if (o == nullptr) return depz::detail::null_argument("o");
    if (depz_status bad = depz::detail::check_out(out)) return bad;
    if (i >= o->tensors.size()) return fail(DEPZ_E_INVALID_ARGUMENT, "index out of range");
    depz::detail::write_out(out, o->tensors[i]);
    return DEPZ_OK;
  });
}

DEPZ_INFERENCE_API void depz_engine_outputs_release(depz_engine_outputs *o) {
  depz::detail::guarded_void([&] { depz::detail::release(o); });
}

DEPZ_INFERENCE_API depz_status depz_engine_session_run(depz_engine_session *s, const depz_tensor_t *inputs,
                                                       size_t n_inputs, depz_tensor_t *outputs, size_t n_outputs) {
  return guarded([&]() -> depz_status {
    if (s == nullptr) return depz::detail::null_argument("s");
    if (n_inputs > 0 && inputs == nullptr) return depz::detail::null_argument("inputs");
    if (n_outputs > 0 && outputs == nullptr) return depz::detail::null_argument("outputs");
    if (depz_status st = check_sizes(inputs, n_inputs, "input")) return st;
    if (depz_status st = check_sizes(outputs, n_outputs, "output")) return st;
    const depz::threads::Neutral neutral;
    return depz::detail::call_extension("engine.run", [&] {
      return s->engine->vt.run(s->session, inputs, n_inputs, outputs, n_outputs);
    });
  });
}

DEPZ_INFERENCE_API depz_status depz_engine_session_parallel_runs(const depz_engine_session *s, int32_t *n) {
  return depz::detail::guarded([&]() -> depz_status {
    if (s == nullptr) return depz::detail::null_argument("s");
    if (n == nullptr) return depz::detail::null_argument("n");
    *n = static_cast<int32_t>(s->slots.size());
    return DEPZ_OK;
  });
}

DEPZ_INFERENCE_API depz_status depz_engine_session_bind(depz_engine_session *s, int32_t slot,
                                                        const depz_tensor_t *inputs, size_t n_inputs,
                                                        depz_tensor_t *outputs, size_t n_outputs) {
  return guarded([&]() -> depz_status {
    if (s == nullptr) return depz::detail::null_argument("s");
    if (slot < 0 || static_cast<size_t>(slot) >= s->slots.size())
      return fail(DEPZ_E_INVALID_ARGUMENT, "no slot of this number", "{\"slots\": " + std::to_string(s->slots.size()) + "}");
    if (n_inputs > 0 && inputs == nullptr) return depz::detail::null_argument("inputs");
    if (n_outputs > 0 && outputs == nullptr) return depz::detail::null_argument("outputs");
    if (depz_status st = check_sizes(inputs, n_inputs, "input")) return st;
    if (depz_status st = check_sizes(outputs, n_outputs, "output")) return st;
    auto &b = *s->slots[static_cast<size_t>(slot)];
    std::lock_guard<std::mutex> lock(b.mutex);
    if (s->engine->vt.bind) {
      depz_status st = depz::detail::call_extension("engine.bind", [&] {
        return s->engine->vt.bind(s->session, slot, inputs, n_inputs, outputs, n_outputs);
      });
      if (st != DEPZ_OK) return st;
    }
    b.inputs.assign(inputs, inputs + n_inputs);
    b.outputs.assign(outputs, outputs + n_outputs);
    b.bound = true;
    return DEPZ_OK;
  });
}

DEPZ_INFERENCE_API depz_status depz_engine_session_run_bound(depz_engine_session *s, int32_t slot) {
  return depz::detail::guarded([&]() -> depz_status {
    if (s == nullptr) return depz::detail::null_argument("s");
    if (slot < 0 || static_cast<size_t>(slot) >= s->slots.size())
      return fail(DEPZ_E_INVALID_ARGUMENT, "no slot of this number");
    auto &b = *s->slots[static_cast<size_t>(slot)];
    std::lock_guard<std::mutex> lock(b.mutex);  // one run per slot at a time; slots run concurrently
    if (!b.bound) return fail(DEPZ_E_INVALID_STATE, "the slot has no buffers bound (depz_engine_session_bind)");
    const depz::threads::Neutral neutral;
    return depz::detail::call_extension("engine.run_bound", [&] {
      if (s->engine->vt.run_bound) return s->engine->vt.run_bound(s->session, slot);
      return s->engine->vt.run(s->session, b.inputs.data(), b.inputs.size(), b.outputs.data(), b.outputs.size());
    });
  });
}

DEPZ_INFERENCE_API void depz_engine_session_release(depz_engine_session *s) {
  depz::detail::guarded_void([&] {
    depz::detail::release(s);
  });
}

DEPZ_INFERENCE_API depz_status depz_describe_engines(depz_context *ctx, depz_engine_list **out) {
  return depz::engines::engines_guarded([&]() -> depz_status {
    if (out == nullptr) return depz::detail::null_argument("out");
    *out = nullptr;
    if (ctx == nullptr) return depz::detail::null_argument("ctx");
    auto list = std::make_unique<depz_engine_list>();
    auto &loader = depz::engines::Loader::process();
    for (const auto &slug : loader.engines()) {
      depz_engine_info_t info{};
      if (depz_status bad = pack_engine_info(loader.describe(slug), info)) return bad;
      list->engines.push_back(info);
    }
    // Outside the lock: the info asks the program (is_available), which may call back in here.
    std::vector<std::shared_ptr<DepzEngine>> own;
    {
      Registry &r = registry();
      std::lock_guard<std::mutex> lock(r.mutex);
      own = r.engines;
    }
    for (auto &e : own) {
      depz_engine_info_t info{};
      if (depz_status bad = program_engine_info(*e, info)) return bad;
      list->engines.push_back(info);
    }
    *out = list.release();
    return DEPZ_OK;
  });
}

DEPZ_INFERENCE_API depz_status depz_engine_list_count(const depz_engine_list *l, size_t *n) {
  return depz::detail::guarded([&]() -> depz_status {
    if (l == nullptr) return depz::detail::null_argument("l");
    if (n == nullptr) return depz::detail::null_argument("n");
    *n = l->engines.size();
    return DEPZ_OK;
  });
}

DEPZ_INFERENCE_API depz_status depz_engine_list_at(const depz_engine_list *l, size_t i, depz_engine_info_t *out) {
  return depz::detail::guarded([&]() -> depz_status {
    if (l == nullptr) return depz::detail::null_argument("l");
    if (depz_status bad = depz::detail::check_out(out)) return bad;
    if (i >= l->engines.size()) return fail(DEPZ_E_INVALID_ARGUMENT, "index out of range");
    depz::detail::write_out(out, l->engines[i]);
    return DEPZ_OK;
  });
}

DEPZ_INFERENCE_API void depz_engine_list_release(depz_engine_list *l) {
  depz::detail::guarded_void([&] {
    depz::detail::release(l);
  });
}

DEPZ_INFERENCE_API depz_status depz_engine_add_search_path(const char *dir) {
  return depz::engines::engines_guarded([&]() -> depz_status {
    if (dir == nullptr) return depz::detail::null_argument("dir");
    depz::engines::Loader::process().add_search_path(dir);
    return DEPZ_OK;
  });
}

DEPZ_INFERENCE_API depz_status depz_engine_probe(const char *slug, depz_engine_info_t *out) {
  return depz::engines::engines_guarded([&]() -> depz_status {
    if (slug == nullptr) return depz::detail::null_argument("slug");
    if (depz_status bad = depz::detail::check_out(out)) return bad;
    if (std::shared_ptr<DepzEngine> e = find_program_engine(slug)) {
      depz_engine_info_t info{};
      if (depz_status bad = program_engine_info(*e, info)) return bad;
      depz::detail::write_out(out, info);
      return DEPZ_OK;
    }
    auto &loader = depz::engines::Loader::process();
    if (!loader.is_sdk_engine(slug))
      return fail(DEPZ_E_NOT_FOUND, "no engine of this slug", "{\"engine\": " + depz::detail::json_string(slug) + "}");
    depz_engine_info_t info{};
    if (depz_status bad = pack_engine_info(loader.probe(slug), info)) return bad;
    depz::detail::write_out(out, info);
    return DEPZ_OK;
  });
}

}  // extern "C"
