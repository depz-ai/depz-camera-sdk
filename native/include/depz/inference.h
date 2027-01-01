/* SPDX-License-Identifier: Apache-2.0 */
/* GENERATED: a copy of contracts/sdk/include/depz/inference.h written by scripts/export_contracts.py. Change the contract, not this copy. */
/* DEPZ Camera SDK - C API, the inference module (libdepz_inference).
 *
 * Models, engines and inference: the catalog (contracts/models.json), what
 * this host runs (contracts/models/engines.json), the cache and the download,
 * a model loaded on an engine; and the program's own engines and models.
 * Contract rules: contracts/sdk/c_api.md; the base types: depz/depz.h.
 */
#ifndef DEPZ_INFERENCE_H
#define DEPZ_INFERENCE_H

#include <depz/depz.h>

#ifdef __cplusplus
extern "C" {
#endif

#ifndef DEPZ_INFERENCE_API
#ifdef DEPZ_BUILDING_INFERENCE
#define DEPZ_INFERENCE_API DEPZ_EXPORT_SYMBOL
#else
#define DEPZ_INFERENCE_API DEPZ_IMPORT_SYMBOL
#endif
#endif

/* ==== Settings ============================================================== */

/* Everything the inference library would otherwise take from the environment
 * (contracts/settings.json "inference_settings", the fields with "c": true).
 * Python: InferenceSettings. The library reads no DEPZ_* variable by itself:
 * depz_inference_config_from_env does, when asked. */
typedef struct {
  uint32_t struct_size;
  uint32_t api_version;          /* = DEPZ_API_VERSION the caller was built with */
  int32_t tensorrt_opt_level;    /* 0..5; default 1 (DEPZ_TENSORRT_OPT_LEVEL) */
  /* Appended (struct_size). */
  const char *model_index;       /* a mirror of the model files: a base URL (https://, file://) serving
                                    each at <base>/<registry slug>, asked instead of the depz.ai
                                    resolver; NULL: the resolver (DEPZ_MODEL_INDEX). Copied by
                                    depz_inference_configure; from_env's points into the environment
                                    or this thread's storage until its next call */
} depz_inference_config_t;

/* Sets struct_size, api_version and every default (inline, as every *_init). */
static inline void depz_inference_config_init(depz_inference_config_t *cfg) {
  memset(cfg, 0, sizeof *cfg);
  cfg->struct_size = (uint32_t)sizeof *cfg;
  cfg->api_version = DEPZ_API_VERSION;
  cfg->tensorrt_opt_level = 1;
}

/* Overwrites the fields of *inout whose DEPZ_* variable is set (contracts/
 * settings.json "inference_settings", vectors "inference_from_env"). */
DEPZ_INFERENCE_API depz_status depz_inference_config_from_env(depz_inference_config_t *inout);

/* Puts the inference settings of a context (the context copies cfg; NULL: the
 * defaults). Models created from then on use them. Python: configure_inference. */
DEPZ_INFERENCE_API depz_status depz_inference_configure(depz_context *ctx,
                                                        const depz_inference_config_t *cfg);

/* ==== Models and engines =================================================== */

/* What a model is the catalog's recommended model for (contracts/models/catalog.json
 * default_for). Python: ModelInfo.default_for, None / "stereo" / "mono". */
typedef int32_t depz_default_for;
enum {
  DEPZ_DEFAULT_FOR_NONE = 0,     /* not a recommended model */
  DEPZ_DEFAULT_FOR_STEREO = 1,   /* for a source with two eyes */
  DEPZ_DEFAULT_FOR_MONO = 2      /* for a source with one eye */
};

/* What a model's depth is (contracts/models.json depth_output). Python: ModelInfo.depth_output,
 * "metric" / "relative_inverse". */
typedef int32_t depz_depth_output;
enum {
  DEPZ_DEPTH_OUTPUT_METRIC = 0,            /* metres (a stereo model; Metric3D) */
  DEPZ_DEPTH_OUTPUT_RELATIVE_INVERSE = 1   /* an affine function of the inverse depth (Depth Anything) */
};

/* One model family of the catalog (contracts/models.json). */
typedef struct {
  uint32_t struct_size;
  char slug[48];                 /* "lite-any-stereo" */
  char label[64];                /* short display name (data) */
  int32_t neural;
  int32_t mono;               /* a monocular depth model */
  int32_t outputs_depth;         /* gives depth itself, not disparity */
  int32_t variant_count;
  /* Appended (struct_size): the catalog's depth facts (contracts/models.json). */
  double max_disparity_px;       /* the largest disparity it outputs, input pixels; 0: no fixed
                                    ceiling or not known */
  int32_t disparity_offset_verified;  /* a disparity offset was measured to work with it */
  int32_t consistency_check;     /* it has the left-right consistency check (a control) */
  /* Appended (struct_size): the catalog's licence and recommendation (contracts/models.json;
   * "" is Python's None). */
  char licence[64];              /* the licence of the weights: "MIT", "non-commercial" */
  char licence_url[256];         /* where the licence is written */
  depz_default_for default_for;  /* the recommended model for a source with two eyes / one eye
                                    (contracts/models/catalog.json); DEPZ_DEFAULT_FOR_NONE */
  char default_variant[48];      /* with default_for: the recommended variant */
  /* Appended (struct_size): what its depth is (DEPZ_DEPTH_OUTPUT_*); a stereo model's is
   * metric (metres from the calibration). Python: ModelInfo.depth_output. */
  depz_depth_output depth_output;
} depz_model_info_t;
DEPZ_INFERENCE_API depz_status depz_model_count(depz_context *ctx, size_t *n);
DEPZ_INFERENCE_API depz_status depz_model_at(depz_context *ctx, size_t i, depz_model_info_t *out);

typedef struct {
  uint32_t struct_size;
  char slug[48];                 /* "v2-s-640x384" */
  char label[64];
  int32_t input_width, input_height;  /* 0, 0: any size (a classical matcher) */
  /* Appended (struct_size): */
  double disparity_error_px;     /* typical disparity error at this size, input pixels; 0 means
                                    none: not measured */
} depz_model_variant_t;
DEPZ_INFERENCE_API depz_status depz_model_variant_at(depz_context *ctx, const char *model_slug, size_t i,
                                                     depz_model_variant_t *out);

/* An engine's coarse hardware class (contracts/models/engines.json "engine_classes"):
 * frozen ids, never renumbered or reused, a class only ever appended; 0 is unknown.
 * The order of the classes is their "rank" there, not these values. Python:
 * EngineInfo.engine_class (the name; a program ranks the classes by the contract's "rank").
 * GENERATED by scripts/export_contracts.py from engines.json (the block between
 * the markers). */
typedef int32_t depz_engine_class_t;
enum depz_engine_class_code {
  DEPZ_ENGINE_CLASS_UNKNOWN = 0,
  /* BEGIN engines.json engine_classes */
  DEPZ_ENGINE_CLASS_CPU = 1,
  DEPZ_ENGINE_CLASS_IGPU = 2,
  DEPZ_ENGINE_CLASS_NVIDIA = 3
  /* END engines.json engine_classes */
};

/* One engine the SDK knows and whether this host runs it. Python: EngineInfo. */
typedef struct {
  uint32_t struct_size;
  char slug[48];                 /* "onnx-cuda", "openvino-GPU.0", "tensorrt-fp16" */
  char kind[16];                 /* runtime: "onnx", "openvino", "tensorrt", "rknn" */
  char device[32];               /* the slug's tail ("" for a bare slug: mnn) */
  int32_t available;          /* this host can run it now */
  depz_status unavailable_code;  /* DEPZ_OK when available, else DEPZ_E_UNAVAILABLE */
  char precisions[32];           /* comma-separated: "fp32,fp16" */
  int32_t explicit_only;      /* runs only when asked for by name */
  char options[64];              /* comma-separated engine options it takes: "cpus,num_threads" */
  /* Appended (struct_size): the native SDK's engine packs (contracts/models/engines.json "packs"). */
  int32_t installed;             /* its plugin and its runtime's files are there (the runtime's version
                                    read from the file, nothing loaded); a program's engine: 1 */
  int32_t usable;                /* -1: not probed yet (depz_engine_probe, or the first open);
                                    0: probed and cannot run here; 1: probed and runs */
  char unavailable_reason[256];  /* "" when available; else why, naming the command that installs
                                    what is missing: "engine pack not installed: depz engines install cpu" */
  char runtime_version[32];      /* the vendor runtime's version as "major.minor.patch", "" when none:
                                    "1.26.0"; TensorRT 10.16.1.11 is "10.16.1" (the reference's form) */
  int32_t untested;              /* the runtime (its full version) is above the pack's
                                    runtime_versions.max_tested */
  /* Appended (struct_size). */
  int32_t hidden;                /* left out of what a host offers (engines.json "hidden"; Python:
                                    list_engines("available") leaves it out): built when asked for by
                                    name, and the rule may still pick one that is not explicit_only;
                                    also one not available on a platform of its engines.json
                                    "engine_platform_unoffered" row (OpenVINO on Android) */
  /* Appended (struct_size). */
  depz_engine_class_t engine_class;  /* DEPZ_ENGINE_CLASS_*: engines.json "engine_class" (an engine it
                                    does not name, a program's own: cpu) */
} depz_engine_info_t;

/* Every engine, in the order of contracts/models/engines.json (order_arm on
 * ARM); a snapshot of the host at the time of the call. */
typedef struct depz_engine_list depz_engine_list;
DEPZ_INFERENCE_API depz_status depz_describe_engines(depz_context *ctx, depz_engine_list **out);
DEPZ_INFERENCE_API depz_status depz_engine_list_count(const depz_engine_list *l, size_t *n);
DEPZ_INFERENCE_API depz_status depz_engine_list_at(const depz_engine_list *l, size_t i, depz_engine_info_t *out);
DEPZ_INFERENCE_API void depz_engine_list_release(depz_engine_list *l);

/* ==== Engine packs: where the SDK's engines find their runtimes =============
 *
 * The SDK's engines are plugins (one per engine kind, shipped with the SDK);
 * the vendor runtimes they need (ONNX Runtime, ...) are components installed
 * into an engines directory by the fetcher (below, or the `depz engines` CLI).
 * Nothing here downloads on its own. The directories searched, in order:
 * those added with depz_engine_add_search_path; DEPZ_ENGINE_PATH (":"-separated,
 * ";" on Windows; ignored in a privileged process: setuid / AT_SECURE); the
 * shared engines directory (~/.local/share/depz/engines; %LOCALAPPDATA%\depz\engines).
 * A directory holds <dir>/_runtimes/<name>-<version>-<hash>/, or a runtime's
 * files themselves (a pip package's library folder). The search paths are
 * the process's, as the engine registry and the one ONNX Runtime a process
 * loads. The plugins come only from the SDK's own folder
 * (<libdir>/depz-engines/), never from these directories. */
DEPZ_INFERENCE_API depz_status depz_engine_add_search_path(const char *dir);

/* Whether an engine runs here: loads its runtime and checks the device and
 * driver (the "usable" level; depz_describe_engines only looks at files).
 * Cached per process. out: as depz_engine_list_at's, with usable 0 or 1. */
DEPZ_INFERENCE_API depz_status depz_engine_probe(const char *slug, depz_engine_info_t *out);

/* The fetcher. Zero-filled (struct_size set) = the defaults. */
typedef struct {
  uint32_t struct_size;
  const char *engines_dir;       /* NULL: the shared engines directory */
  const char *index_mirror;      /* NULL: DEPZ_ENGINE_INDEX, else the manifest's URLs; a base URL
                                    (https://, file://) that serves the pinned files by name */
  const char *platform;          /* NULL: this host; "linux-x86_64", "linux-aarch64", "macos-arm64",
                                    "windows-amd64", "windows-arm64" (pack only: another host's) */
  const char *accept_licenses;   /* comma-separated licences accepted: "nvidia,rockchip" */
  const char *ref_id;            /* the SDK install that references what it installs; NULL:
                                    "depz-native-<version>" */
} depz_engines_options_t;
static inline void depz_engines_options_init(depz_engines_options_t *o) {
  memset(o, 0, sizeof *o);
  o->struct_size = (uint32_t)sizeof *o;
}

/* Every pack of the manifest for the platform: JSON into the caller's buffer
 * ({"engines_dir", "platform", "packs": [{"name", "engines", "offered" (the
 * pack has files for the platform), "installed", "download_size", "disk_size",
 * "components": [{..., "source": "download" or "bundled"}]}]}). A bundled
 * component ships with the SDK (beside its plugins): installed when its file
 * is there, download_size 0. */
DEPZ_INFERENCE_API depz_status depz_engines_list(const depz_engines_options_t *o, char *json, size_t cap,
                                                 size_t *needed);
/* Downloads (resuming an interrupted download), checks sha256 and size,
 * extracts the manifest's files and renames them into place, under the
 * directory's lock (another install holding it, of any DEPZ SDK, is waited
 * for: DEPZ_PROGRESS_DETAIL_WAITING_FOR_OTHER);
 * writes this install's ref file. progress (NULL: nobody is told; there is no context here):
 * DEPZ_PROGRESS_STEP_ENGINES, an item per file, its bytes, then checking and unpacking; nothing when all is
 * there. A cancel keeps the bytes that came for the next install and nothing half unpacked. packs: comma-separated.
 * A component this host cannot run (glibc, macOS, arch) is refused with the
 * reason (DEPZ_E_UNSUPPORTED_PLATFORM) before anything is downloaded. A
 * bundled component (it ships with the SDK) needs nothing: DEPZ_OK, nothing
 * written; its file missing from the SDK is DEPZ_E_NOT_FOUND. depz_engines_pack
 * adds nothing for it; depz_engines_verify hashes it. */
DEPZ_INFERENCE_API depz_status depz_engines_install(const depz_engines_options_t *o, const char *packs,
                                                    depz_progress_event_fn progress, void *user);
/* Installs the packs an archive of depz_engines_pack names; no network. Every
 * file of the archive must be one this SDK's manifest pins for those packs on
 * this host (size and sha256); anything else, or a component the manifest
 * does not list, is refused before anything is installed. */
DEPZ_INFERENCE_API depz_status depz_engines_install_from(const depz_engines_options_t *o, const char *archive,
                                                         depz_progress_event_fn progress, void *user);
/* Downloads and checks the packs' pinned files for o->platform (any
 * platform) and writes them, as downloaded, into an archive (tar) at
 * archive_path, for depz_engines_install_from on a host without network. */
DEPZ_INFERENCE_API depz_status depz_engines_pack(const depz_engines_options_t *o, const char *packs,
                                                 const char *archive_path, depz_progress_event_fn progress, void *user);
/* Re-hashes every installed file. A difference: DEPZ_E_IO_ERROR, details
 * {"mismatched": [...]}. *checked: the files hashed. */
DEPZ_INFERENCE_API depz_status depz_engines_verify(const depz_engines_options_t *o, size_t *checked);
/* Removes the components no ref file names (another SDK's ref keeps
 * them) and the completed downloads (an unfinished one stays, to resume);
 * only when called. *removed: the components removed. */
DEPZ_INFERENCE_API depz_status depz_engines_prune(const depz_engines_options_t *o, size_t *removed);

/* The most region sizes depz_model_support_t carries. Raising it changes the
 * struct's size: an ABI change (a contract test fails when a list is longer). */
#define DEPZ_MAX_REGION_SIZES 64

/* Which input sizes a model or a region may use (Python: "any" / "listed"):
 * depz_model_support_t's region_kind, depz_input_sizes_t's kind. */
typedef int32_t depz_input_size_kind;
enum {
  DEPZ_INPUT_SIZE_LISTED = 0,    /* only the sizes given */
  DEPZ_INPUT_SIZE_ANY = 1        /* any size of the engine's multiple */
};

/* Whether an engine may run a model at a size (contracts/models/engines.json
 * model_support). Pure: no download, says nothing about the host. Python:
 * ModelSupport. */
typedef struct {
  uint32_t struct_size;
  int32_t ok;
  char code[32];                 /* "" when ok, else an engines.json model_support code:
                                    "not_offered", "precision_not_verified", ... */
  char precision[8];             /* the precision the engine computes the model in (compat.json:
                                    "fp32", "fp16", "tf32"), "" for the engine's own default */
  int32_t verified;
  /* Appended (struct_size). */
  char reason[512];              /* "" when ok, else the sentence for people (Python: reason) */
  /* Appended (struct_size): the inputs a region of the variant's whole frame may use. */
  depz_input_size_kind region_kind; /* DEPZ_INPUT_SIZE_ANY: the region's own size;
                                    DEPZ_INPUT_SIZE_LISTED: one of region_sizes */
  int32_t region_size_count;     /* LISTED: the sizes; 0 with ANY (or none smaller) */
  int32_t region_sizes[DEPZ_MAX_REGION_SIZES][2]; /* (h, w) - height first, as Python's
                                    ModelSupport.region_sizes - smallest first */
  /* Appended (struct_size): the limits of a region and of a model input, in pixels at the model's
     density (contracts/models/engines.json region_limits; Python: ModelSupport.region_limits, a
     RegionLimits record, its fields without the region_limits_ prefix). */
  int32_t region_limits_min_width;          /* the narrowest region the helpers produce */
  int32_t region_limits_min_height;         /* the lowest */
  int32_t region_limits_good_width;         /* below these the networks measurably lose accuracy */
  int32_t region_limits_good_height;
  int32_t region_limits_input_multiple;     /* a network's input sides are multiples of it */
  int32_t region_limits_left_margin_max_px; /* columns of real scene left of a region in the input: */
  int32_t region_limits_left_margin_share;  /* min(left_margin_max_px, region width / left_margin_share) */
  /* Appended (struct_size): the smallest input the engine computes the model correctly at
     (compat.json min_input of the entry that decides the model on the engine; an input with a
     side below it is refused: below_min_input). 0, 0: no such floor. Python:
     ModelSupport.min_input, (h, w) or None. */
  int32_t min_input_height;
  int32_t min_input_width;
} depz_model_support_t;
/* in_w, in_h: the model input; 0, 0: the variant's own size. variant NULL: none (the
 * rules of the family; a size then comes only from in_w, in_h). On the Rockchip NPU
 * (rknn-npu) and on mnn the answer depends on this board's processor
 * (/proc/device-tree/compatible): the files DEPZ built for it, the precision chosen
 * for it. On TensorRT it depends on GPU 0's compute capability (compat.json verified_on):
 * precision is the one offered for its arch, and a lower one offered for other archs
 * only is ok with verified 0. */
DEPZ_INFERENCE_API depz_status depz_model_support(depz_context *ctx, const char *slug, const char *variant,
                                                  const char *engine, int32_t in_w, int32_t in_h,
                                                  depz_model_support_t *out);

/* The model to run on engine when nobody chooses one, on this host: has_default 1 and the
 * family and variant (always a whole frame), or has_default 0 (family, variant "") - no
 * default for this engine on this host (the caller's applies: the catalog's recommended
 * model, default_for).
 * The Rockchip NPU (an engine of kind rknn): the prebuilt default of this board's
 * processor (contracts/models/prebuilt_sizes.json); else this board's default
 * (contracts/models/devices.json boards, depz_board_info's board) on the engines it
 * names. engine NULL: has_default 0. Pure data, a recommendation: the SDK never applies it
 * (depz_inference_create takes the model it is given). Fills *out (struct_size set by
 * the caller). Python: default_model (engines.model_policy) -> (family, variant) or None. */
typedef struct {
  uint32_t struct_size;
  int32_t has_default;           /* 0: no default for this engine on this host */
  char family[48];               /* the model family: "lite-any-stereo" */
  char variant[48];              /* its variant: "v2-s-640x384" */
} depz_model_default_t;
DEPZ_INFERENCE_API depz_status depz_model_default(depz_context *ctx, const char *engine, depz_model_default_t *out);
/* The model for a depth source of one eye (a mono camera, or a monocular model on one eye of a
 * stereo camera), whatever the engine: the catalog's family whose default_for is
 * DEPZ_DEFAULT_FOR_MONO and its default_variant (contracts/models/catalog.json: Metric3D);
 * has_default 0 when the catalog names none. Pure data, as depz_model_default. Python:
 * default_model(engine_slug, mono=True). */
DEPZ_INFERENCE_API depz_status depz_model_default_mono(depz_context *ctx, depz_model_default_t *out);

/* Which model input sizes depz_inference_create's in_w, in_h accept for a model of the
 * catalog on engine: fills *out (struct_size set by
 * the caller), as depz_model_support_t's region_kind / region_sizes.
 * kind DEPZ_INPUT_SIZE_ANY: any size whose sides are multiples of engines.json
 * region_limits.input_multiple (a classical matcher, or a network with a free-size file on an
 * engine that pins a shape at load); sizes then the catalog's, for reference.
 * kind DEPZ_INPUT_SIZE_LISTED: only the sizes given (the catalog's variants; on an engine that
 * runs only files built ahead for the device, the Rockchip NPU, the sizes DEPZ built for this
 * board's processor, none when the model is not offered there).
 * sizes[0 .. count): (h, w) - height first, as region_sizes and Python's (H, W) - the
 * variants' once each, in the catalog's order (the prebuilt list: smallest first); more than
 * DEPZ_MAX_INPUT_SIZES: DEPZ_E_INTERNAL.
 * engine NULL or "": the engine the default rule (depz_inference_create's) takes for the
 * model's recommended variant (else its first) on this host; when no installed engine may run
 * it: LISTED, the catalog's sizes (a classical matcher: ANY, the catalog's sizes). An engine
 * slug in any case; a slug whose kind engines.json does not know is taken as it is and pins
 * nothing: LISTED, the catalog's sizes (no error). Pure: no download.
 * ctx, slug or out NULL: DEPZ_E_INVALID_ARGUMENT. An unknown model: DEPZ_E_NOT_FOUND.
 * Python: input_size_support(slug, engine) -> ("any" | "listed", ((h, w), ...)). */
/* Part of the ABI, never changed: depz_input_sizes_t's layout depends on it. */
#define DEPZ_MAX_INPUT_SIZES 64
typedef struct {
  uint32_t struct_size;
  depz_input_size_kind kind;
  int32_t count;                 /* sizes in use */
  int32_t sizes[DEPZ_MAX_INPUT_SIZES][2]; /* (h, w) - height first */
} depz_input_sizes_t;
DEPZ_INFERENCE_API depz_status depz_model_input_sizes(depz_context *ctx, const char *slug, const char *engine,
                                                      depz_input_sizes_t *out);

/* An engine slug's two parts: the JSON object {"kind": "<kind>", "device_or_ep": "<tail>"},
 * split at the first "-": the kind lowercased, the tail as it is ("openvino-GPU.0":
 * "openvino", "GPU.0"); a bare kind of ASCII letters, digits and "_" has the tail ""
 * ("MNN": "mnn", ""). Whether the engine exists is not asked: a well-formed slug of no
 * engine ("bogus") parses, and depz_model_support answers it unknown_engine,
 * depz_inference_create / depz_model_files DEPZ_E_INVALID_ARGUMENT (depz_describe_engines).
 * slug NULL or "", an empty part ("-", "a-", "-x"), a bare word of other characters, or not
 * ASCII: DEPZ_E_INVALID_ARGUMENT, the reference's message,
 * details {"engine": "<slug>"} ("None" for NULL). buf: the buffer
 * rule of depz_last_error_details. Vectors: contracts/model-support/engine_slugs.json.
 * Python: parse_engine_slug (engines) -> (kind, device_or_ep). */
DEPZ_INFERENCE_API depz_status depz_engine_parse_slug(const char *slug, char *buf, size_t cap, size_t *needed);

/* Whether depz_inference_create with the same arguments starts from the cache, without the
 * network: the files of the engine are there. engine NULL: of any engine the default rule would
 * try (one whose file cannot be had gives way to the next; with the network the first engine's
 * file is still downloaded then). */
DEPZ_INFERENCE_API depz_status depz_model_is_cached(depz_context *ctx, const char *slug, const char *variant,
                                                    const char *engine, int32_t in_w, int32_t in_h,
                                                    int32_t *is_cached);

/* Downloads (and checks) the files of a model for an engine and size. Blocks.
 * Not offered: DEPZ_E_MODEL_NOT_OFFERED before anything is downloaded. The files
 * go to <root>/models/ (the context's cache root: depz_context_cache_dir). A file's URL comes from the model registry's resolver
 * (https://depz.ai/api/public/get-model-file-link?slug=...), or, with the
 * context's depz_inference_config_t.model_index, <model_index>/<slug> (a mirror:
 * https://, file://; its files are checked against the same sha256 and size). A failed download:
 * DEPZ_E_DOWNLOAD_FAILED, nothing cached. progress (NULL: the context's): DEPZ_PROGRESS_STEP_DOWNLOAD, an
 * item per file that is not cached; nonzero cancels (DEPZ_E_ABORTED). What came of a file whose sha256
 * is known stays beside its place, never as the model, and the next call goes on from it; after 7 days
 * without one it is deleted. */
DEPZ_INFERENCE_API depz_status depz_model_download(depz_context *ctx, const char *slug, const char *variant,
                                                   const char *engine, int32_t in_w, int32_t in_h,
                                                   depz_progress_event_fn progress, void *user);

/* The files depz_model_download fetches (and depz_inference_create runs) for the same
 * arguments: a JSON array of absolute paths under the context's cache root, the entry
 * point first ([] for a classical matcher). Python: download_model's return value.
 * Downloads nothing and does not need the files to be there; the request is checked as
 * depz_model_download checks it (DEPZ_E_MODEL_NOT_OFFERED, DEPZ_E_NOT_FOUND, ...).
 * Buffer rule as depz_last_error_details. */
DEPZ_INFERENCE_API depz_status depz_model_files(depz_context *ctx, const char *slug, const char *variant,
                                                const char *engine, int32_t in_w, int32_t in_h, char *buf,
                                                size_t cap, size_t *needed);

/* What the engine caches under the context's cache root hold for one model variant
 * (Python: engine_cache_status -> EngineCacheStatus): its TensorRT plans (any precision,
 * TensorRT version or GPU), their bytes with their descriptions, the optimization level
 * the newest was built with. Reads file names and the plans' descriptions only. An
 * unknown family or variant: DEPZ_E_NOT_FOUND. */
typedef struct {
  uint32_t struct_size;
  int32_t tensorrt_plans;
  int64_t tensorrt_bytes;
  int32_t tensorrt_opt_level;    /* 0-5; a description without one: 3 (TensorRT's own default);
                                    -1: no plan (Python None) */
} depz_engine_cache_status_t;
DEPZ_INFERENCE_API depz_status depz_engine_cache_status(depz_context *ctx, const char *family, const char *variant,
                                                        depz_engine_cache_status_t *out);

/* Deletes engine caches under the context's cache root (Python: clear_engine_caches);
 * downloaded models are kept. kinds: comma-separated engine kinds ("openvino", "onnx",
 * "tensorrt", "mnn": a program's own ONNX files converted on the device; the catalog's MNN
 * files are downloads, kept; "coreml" / "migraphx": ONNX Runtime's CoreML / MIGraphX compiled
 * models); NULL or "":
 * all, in that order. family and variant (both or neither): only
 * that variant's TensorRT plans and their descriptions; kinds must then be NULL or
 * "tensorrt". Checked in this order, nothing deleted on a failure: an unknown kind, one of
 * family / variant, another kind with a family (DEPZ_E_INVALID_ARGUMENT), an unknown family
 * or variant (DEPZ_E_NOT_FOUND). buf: a JSON array of what was deleted (the folders, or
 * the variant's files), buffer rule as depz_last_error_details, but the caches are cleared
 * BEFORE the list is written: a buffer that is too small gives DEPZ_E_INVALID_ARGUMENT
 * and *needed with the caches already cleared, and the list is lost (buf NULL, cap 0:
 * clear without the list). A file that cannot be deleted does not stop the rest. Call it
 * with no engine running. */
DEPZ_INFERENCE_API depz_status depz_engine_caches_clear(depz_context *ctx, const char *kinds, const char *family,
                                                        const char *variant, char *buf, size_t cap,
                                                        size_t *needed);

typedef struct depz_inference depz_inference;

/* Loads a model on an engine. Blocks (an engine build can take minutes).
 * slug and variant are required: there is no default model.
 * engine given: exactly that engine, or DEPZ_E_MODEL_NOT_OFFERED /
 * DEPZ_E_UNAVAILABLE; never another. engine NULL: the first engine of the
 * engines.json order that this host has, that is not explicit-only and for
 * which depz_model_support is ok and verified; none: DEPZ_E_UNAVAILABLE.
 * Downloads on first use (Python: build_inference): every refusal above (and a wrong
 * option, DEPZ_E_INVALID_ARGUMENT) comes before anything is downloaded; then the files
 * that are not cached are fetched exactly as depz_model_download fetches them (to
 * <cache_dir>/models/, from model_index or the model registry, size and sha256 checked,
 * one process per file): a failed download (offline included) DEPZ_E_DOWNLOAD_FAILED,
 * nothing cached. progress (NULL: the context's): DEPZ_PROGRESS_STEP_DOWNLOAD as there; then
 * DEPZ_PROGRESS_STEP_PREPARE while the engine is created for a network (none for a classical matcher), with
 * DEPZ_PROGRESS_DETAIL_BUILDING while TensorRT makes the plan. With a function the engine is created on a
 * thread of the library and this one reports; the plan is built in a process of its own (depz_engine_build,
 * in depz-engines/ beside the plugins). A cancel returns DEPZ_E_ABORTED at once with nothing created, and ends
 * that process: nothing half written is ever taken for a plan. A program that ends during a build ends at once
 * too. One exception, logged as a warning when it happens: where that process cannot be started (the file is
 * missing, no cache folder, little free disk) the plan is built inside the program, which nothing can
 * interrupt: a cancel then returns at the build's end. Without a function: built on the calling thread.
 * A cached file costs only stat() calls. To run without network access, fetch first
 * with depz_model_download, or set model_index to a mirror (a local folder or server). */
DEPZ_INFERENCE_API depz_status depz_inference_create(depz_context *ctx, const char *slug, const char *variant,
                                                     const char *engine, int32_t in_w, int32_t in_h,
                                                     depz_progress_event_fn progress, void *user,
                                                     depz_inference **out);

/* Options of the engine that runs a model: contracts/models/engines.json
 * "options" of its kind (depz_engine_info_t.options names them). Zero-filled
 * (struct_size set) = the engine's defaults. The common knobs are fields;
 * an engine's own extras are named items with JSON values. An option the
 * engine does not take (a field set or an item), a name twice, or a wrong
 * value: DEPZ_E_INVALID_ARGUMENT before anything is loaded, the message and
 * details naming it (details: engine and options, or engine and option); a
 * name is never ignored. Append-only: a caller built against an older
 * header passes its smaller struct_size and gets the defaults for the rest.
 * A classical matcher (no engine) takes num_threads alone (engines.json
 * "classical_options"): the threads of the SDK's OpenCV, one number for the
 * process, decoding included; the disparity is the same at every number.
 * Python: build_inference(..., engine_options={"num_threads": 4,
 * "max_concurrent_runs": 2}). */
enum {
  DEPZ_CPUS_DEFAULT = 0,  /* not given: the engine's default ("big" for mnn) */
  DEPZ_CPUS_BIG = 1,      /* the fastest cluster of a big.LITTLE CPU */
  DEPZ_CPUS_LITTLE = 2,   /* the slowest cluster */
  DEPZ_CPUS_ALL = 3,      /* every core the process may use */
  DEPZ_CPUS_LIST = 4      /* the cores of cpu_list */
};
/* One engine-specific option: its name (one of engines.json "options" of the
 * engine's kind other than the fields' - "do_models_cache" (openvino),
 * "builder_optimization_level" (tensorrt), ...) and its value as JSON text:
 * "true", "3". cpus, num_threads and max_concurrent_runs are
 * fields, never items: an item of one of these names is that option's wrong
 * value (DEPZ_E_INVALID_ARGUMENT naming it, after the check that the engine
 * takes the option - how a binding passes a value the field cannot hold,
 * num_threads=0 or cpus="middle", to get the reference's error). tensorrt's
 * builder_optimization_level, not given: depz_inference_config_t's
 * tensorrt_opt_level (depz_inference_configure).
 * struct_size: sizeof(depz_engine_option_t) of the
 * header the caller was built with, the same in every item of the list
 * (another: DEPZ_E_UNSUPPORTED_VERSION). */
typedef struct {
  uint32_t struct_size;
  const char *name;
  const char *value;
} depz_engine_option_t;
typedef struct {
  uint32_t struct_size;
  int32_t cpus;              /* DEPZ_CPUS_* (mnn) */
  int32_t cpu_list[64];      /* DEPZ_CPUS_LIST: core numbers */
  int32_t cpu_list_count;
  int32_t num_threads;       /* the threads inside one run (onnx, openvino,
                                mnn); 0: the default - the CPUs this process
                                may use (a container's quota and the
                                affinity, never the host's core count; the
                                fast cores of a big.LITTLE CPU), at most
                                engines.json default_threads.max */
  /* Appended (struct_size). */
  int32_t max_concurrent_runs;          /* the runs in flight at once (onnx,
                                           openvino, rknn); 0: the default */
  const depz_engine_option_t *items;    /* the engine's own extras */
  size_t count;                         /* items' count; 0: none */
} depz_engine_options_t;

/* As depz_inference_create, with engine options (NULL: none). */
DEPZ_INFERENCE_API depz_status depz_inference_create_with_options(depz_context *ctx, const char *slug,
                                                                  const char *variant, const char *engine,
                                                                  int32_t in_w, int32_t in_h,
                                                                  const depz_engine_options_t *options,
                                                                  depz_progress_event_fn progress, void *user,
                                                                  depz_inference **out);
DEPZ_INFERENCE_API void depz_inference_release(depz_inference *inf);

/* One more reference (a stage that runs an inference holds one); returns inf. */
DEPZ_INFERENCE_API depz_inference *depz_inference_retain(depz_inference *inf);

/* What an inference runs. */
typedef struct {
  uint32_t struct_size;
  char model[48];                /* model slug */
  char variant[48];
  char engine[48];               /* "" for an own model that names none */
  int32_t input_width, input_height;  /* 0, 0: any size (a classical matcher) */
  int32_t mono;                  /* a monocular depth model */
  int32_t outputs_depth;         /* gives depth itself, not disparity */
  /* Appended (struct_size). */
  int32_t max_concurrent_runs;   /* the runs its engine takes at once (the
                                    engine option max_concurrent_runs:
                                    depz_engine_session_parallel_runs; Python
                                    engine_info().max_concurrent_runs); 1 for
                                    a model without an engine. A pipeline
                                    keeps one frame more in flight. */
  /* Appended (struct_size). The model's disparity ceiling, input pixels: the catalog's
   * max_disparity_px when the catalog has a model of this slug, else the own model's
   * (depz_model_vtable_t.max_disparity_px); 0: no fixed ceiling or not known. Python:
   * DepthInferenceBase.max_disparity_px (None: 0). The depth stage's reliability filter
   * drops what is within range_margin of it (plus the canvas's right shift). */
  double max_disparity_px;
  /* Appended (struct_size). Its display name (Python InferenceBase.label): an own model's
   * depz_model_vtable_t.label, else the reference's rule - a classical matcher "SGBM (360x640)"
   * / "StereoBM (360x640)" (its input, h x w), a model on an engine "<slug> on <engine>", else
   * the slug. Cut to fit at a character boundary. */
  char label[128];
  /* Appended (struct_size). 1 when a disparity offset was measured to work with the model:
   * the catalog's disparity_offset_verified when the catalog has a model of this slug, else
   * 0 (an own model). Python: DepthInferenceBase.disparity_offset_verified. */
  int32_t disparity_offset_verified;
} depz_inference_info_t;
DEPZ_INFERENCE_API depz_status depz_inference_info(const depz_inference *inf, depz_inference_info_t *out);

/* Runs the model once on a canvas pair: BGR8 images of the model's input size
 * (any size when it has none); right NULL for a mono model. out: F32 of the
 * size of left, caller-owned, out_stride_bytes its row stride: disparity in
 * canvas pixels, or depth in metres when outputs_depth. Blocks. What the depth
 * stage calls on every frame. */
DEPZ_INFERENCE_API depz_status depz_inference_infer(depz_inference *inf, const depz_image_t *left,
                                                    const depz_image_t *right, float *out,
                                                    int32_t out_stride_bytes);

/* The engine's first run (Python DepthInferenceBase.warmup: one run with every
 * input zero; a GPU's or NPU's first compile happens here). Blocks. An own
 * model without warmup: nothing. What the depth stage calls before the first
 * frame. */
DEPZ_INFERENCE_API depz_status depz_inference_warmup(depz_inference *inf);

/* The canvas intrinsics in px (Python DepthInferenceBase.set_intrinsics):
 * the models that use them (Metric3D: its metric depth) keep them; the
 * others ignore them. What the depth stage calls when the canvas changes. */
DEPZ_INFERENCE_API depz_status depz_inference_set_intrinsics(depz_inference *inf, double fx, double fy, double cx,
                                                             double cy);

/* Sets one of the model's controls (Python: the model's control_set, SgbmInference's
 * block_size): the controls a pipeline's DEPZ_SCOPE_INFERENCE reaches on the depth stage
 * that runs this inference - the same values, the same coercion (clamped, snapped) and the
 * same errors as depz_control_set_number / _text with that scope: a name the model has not
 * (an own model's: its vtable's control_*): DEPZ_E_NOT_FOUND; a value it does not take, a read-only control:
 * DEPZ_E_INVALID_ARGUMENT. _text for an enum of words, _number otherwise. Waits for a
 * running infer; the next one runs with the value. inf, name or value NULL:
 * DEPZ_E_INVALID_ARGUMENT. */
DEPZ_INFERENCE_API depz_status depz_inference_control_set_number(depz_inference *inf, const char *name,
                                                                 double value);
DEPZ_INFERENCE_API depz_status depz_inference_control_set_text(depz_inference *inf, const char *name,
                                                               const char *value);
/* One of the model's controls with the value in force (Python: the model's control_get), also
 * after a pipeline's DEPZ_SCOPE_INFERENCE or depz_depth_stage_fit_scale changed it: the record
 * of depz_control_get with that scope. Errors and waiting as the set. */
DEPZ_INFERENCE_API depz_status depz_inference_control_get(depz_inference *inf, const char *name,
                                                          depz_control_t *out);

/* What a model's engine really runs as: the precision a TensorRT plan was
 * built in, its layers kept in FP32, its optimization level, which the slug
 * alone does not say. Python: InferenceBase.engine_info() ->
 * RunningEngineInfo, None when has_engine is 0. "" and -1 are Python's None. */
typedef struct {
  uint32_t struct_size;
  int32_t has_engine;            /* 0: a model without an engine (a classical matcher, an own
                                    model that reports none); the rest "" / -1 */
  char slug[48];                 /* the engine's slug: "tensorrt-fp16" */
  char precision[8];             /* "fp16" / "fp32"; "": the runtime's default for the device
                                    (OpenVINO without a precision, ONNX Runtime). A TensorRT FP16
                                    build that failed its check: "fp32" */
  int32_t fp32_layers;           /* TensorRT: the layers an FP16 build kept in FP32; -1: other engines */
  int32_t total_layers;          /* TensorRT: the plan's layers; -1: other engines */
  int32_t opt_level;             /* TensorRT: the builder optimization level (0-5); -1: other engines */
  int32_t max_concurrent_runs;   /* the runs in flight at once (the engine option
                                    max_concurrent_runs: the engine's pool,
                                    depz_engine_session_parallel_runs); 1 when has_engine is 0 */
} depz_running_engine_info_t;
/* Fills *out (struct_size set by the caller). Vectors: contracts/engine-info/. */
DEPZ_INFERENCE_API depz_status depz_inference_engine_info(const depz_inference *inf,
                                                          depz_running_engine_info_t *out);

/* ==== Extensions: an own engine ============================================ */

/* An engine runs model files: Python InferenceEngine (input_shapes, submit,
 * shutdown). A registered engine is one more engine of
 * depz_describe_engines and of depz_engine_open, by its slug. The registry is
 * the process's (Python: the engine registry). Vtable rules: depz.h,
 * Extensions. */

typedef int32_t depz_tensor_type;
enum { DEPZ_TENSOR_F32 = 1, DEPZ_TENSOR_F16 = 2, DEPZ_TENSOR_U8 = 3, DEPZ_TENSOR_I32 = 4, DEPZ_TENSOR_I64 = 5 };

/* A tensor: dense, row-major. For a shape only (depz_engine_session_input),
 * data is NULL and size_bytes 0. */
typedef struct {
  uint32_t struct_size;
  depz_tensor_type type;
  int32_t rank;                  /* 0..8 */
  int64_t shape[8];              /* -1: a dimension of any size */
  void *data;
  size_t size_bytes;
} depz_tensor_t;

/* The library's buffer for output i of a run whose outputs the engine sizes
 * (depz_engine_vtable_t.run_outputs): output carries the type, rank and
 * shape the run gave (its data and size_bytes are not read). It returns
 * memory for exactly those (size_bytes of a dense row-major tensor), owned
 * by the library; NULL with the thread's last error set (an index out of
 * order, a second call for one output, a bad type, rank or dimension): the
 * engine returns that error's code (depz_last_error) and writes nothing. */
typedef void *(*depz_output_alloc_fn)(void *alloc_user, size_t i, const depz_tensor_t *output);

typedef struct {
  uint32_t struct_size;
  const char *slug;              /* "my-npu": unique among the engines; copied */
  const char *kind;              /* the runtime, "custom" when NULL; copied */
  const char *precisions;        /* comma-separated, "fp32" when NULL; copied */
  void *user;
  /* Whether this host can run it now. NULL: always. */
  int32_t (*is_available)(void *user);
  /* Loads a model file; *session: the engine's own state for it. Required. */
  depz_status (*open)(void *user, const char *model_path, void **session);
  /* The model's inputs, in declared order (Python input_shapes). */
  size_t (*input_count)(void *session);
  depz_status (*input_at)(void *session, size_t i, depz_tensor_t *out);
  /* One run: reads the inputs, writes the outputs' data (buffers of the
   * caller, of the sizes the model gives). Blocks. Required. */
  depz_status (*run)(void *session, const depz_tensor_t *inputs, size_t n_inputs,
                     depz_tensor_t *outputs, size_t n_outputs);
  /* Frees a session. Required. */
  void (*close)(void *session);
  /* The engine is unregistered and no session is left: free user. */
  void (*release)(void *user);
  /* Appended (struct_size). NULL: open with no options only. options_json:
   * the engine's options, a JSON object ("{}" for none): the SDK's onnx
   * engines take "num_threads" (ONNX Runtime's intra-op threads, the CPU
   * provider; default: the CPUs this process may use, at most
   * engines.json default_threads.max), "max_concurrent_runs" (the runs at
   * once, default 1) and "input_shape" (the shape input_at reports for an
   * input of its rank whose dimensions are free; ONNX Runtime takes any
   * shape at run time);
   * the openvino engines "num_threads" (INFERENCE_NUM_THREADS, the CPU
   * device), "max_concurrent_runs" (the runs at once, default 2), "precision"
   * ("fp32" / "fp16"; absent: the device's default), "cache_dir" (the SDK
   * cache root: compiled blobs in <cache_dir>/openvino; absent: no cache),
   * "do_models_cache" (false: no cache) and "input_shape" (pins every input
   * of its rank), as the reference's OpenVINOEngine;
   * mnn takes "cpus" ("big", "little", "all" or a list of core numbers),
   * "num_threads" (MNN's threads; default: the cores of cpus, no more than
   * the process may use) and "precision" ("fp32", "fp16"), and runs
   * a prebuilt .mnn file (no converter in the native SDK). The onnx,
   * openvino and mnn engines also take "output_name": the session has that
   * one output of the model (a name it does not have: DEPZ_E_NOT_FOUND), as
   * the reference's engines run one; without it, every output of the model,
   * in declared order (the reference runs the first). */
  depz_status (*open_with_options)(void *user, const char *model_path, const char *options_json, void **session);
  /* The runs worth making at once on this session (N slots sharing the
   * model's weights). NULL: 1. */
  int32_t (*parallel_runs)(void *session);
  /* Binds caller-owned buffers to a slot once, then run_bound runs it with
   * no allocation; runs of different slots may be concurrent. NULL: the
   * library keeps the tensors and calls run. */
  depz_status (*bind)(void *session, int32_t slot, const depz_tensor_t *inputs, size_t n_inputs,
                      depz_tensor_t *outputs, size_t n_outputs);
  depz_status (*run_bound)(void *session, int32_t slot);
  /* Appended (struct_size). The session's outputs, in declared order, as
   * input_count / input_at: type, rank and shape, -1 for a dimension the
   * model leaves free until a run; rank 0 when the engine knows the shape
   * only after a run (mnn). NULL: the engine lists no outputs. Neither count
   * has a status: one that fails sets its error with depz_error_set, and the
   * call that asked fails with it (as a source's camera_controls_count). */
  size_t (*output_count)(void *session);
  depz_status (*output_at)(void *session, size_t i, depz_tensor_t *out);
  /* Appended (struct_size). What the session runs as (depz_engine_session_running_info,
   * and depz_inference_engine_info of a model on it; the library sets struct_size,
   * has_engine 1 and slug, the rest "" / -1, before the call). NULL: the slug and the
   * "precision" option the session was opened with, if any (Python
   * InferenceEngine.engine_info's default). Called on the thread of the caller of
   * those functions, possibly while a run of the session is under way. A failure
   * status fails the call with that status and the message the callback set
   * (depz_error_set). */
  depz_status (*running_info)(void *session, depz_running_engine_info_t *out);
  /* Appended (struct_size). One run whose outputs the engine sizes
   * (depz_engine_session_run_outputs): reads the inputs, runs, then for each
   * output in order (output_count of them) calls alloc(alloc_user, i, its
   * type, rank and shape) once and writes the output's data into the buffer
   * it returns. For an output of a free dimension (-1 or rank 0 in
   * output_at): its shape is the run's. A run whose output breaks the
   * model's rule (empty, or not of the declared rank and static dimensions;
   * the reference's checked_output) fails DEPZ_E_INTERNAL with the details
   * "shape" (the run's) and "declared" (output_at's, -1 for a free
   * dimension; null for rank 0) before any alloc of that output. Blocks;
   * thread-safe as run. NULL: the library allocates the outputs of
   * output_at (each dimension known; else DEPZ_E_NOT_IMPLEMENTED) and calls
   * run. */
  depz_status (*run_outputs)(void *session, const depz_tensor_t *inputs, size_t n_inputs,
                             depz_output_alloc_fn alloc, void *alloc_user);
} depz_engine_vtable_t;

/* A slug that is taken: DEPZ_E_INVALID_ARGUMENT. */
DEPZ_INFERENCE_API depz_status depz_engine_register(const depz_engine_vtable_t *vt);
/* Takes it out of the registry; its open sessions stay valid. Unknown: DEPZ_E_NOT_FOUND. */
DEPZ_INFERENCE_API depz_status depz_engine_unregister(const char *slug);

/* A model file loaded on an engine: what an own model (below) runs. A slug that is no
 * engine (neither the SDK's nor a registered one): DEPZ_E_INVALID_ARGUMENT, details
 * {"engine": slug} (Python make_engine: invalid_argument). */
typedef struct depz_engine_session depz_engine_session;
DEPZ_INFERENCE_API depz_status depz_engine_open(const char *engine, const char *model_path,
                                                depz_engine_session **out);
DEPZ_INFERENCE_API depz_status depz_engine_session_input_count(const depz_engine_session *s, size_t *n);
DEPZ_INFERENCE_API depz_status depz_engine_session_input(const depz_engine_session *s, size_t i,
                                                         depz_tensor_t *out);
/* A tensor whose shape is more bytes than memory can hold: DEPZ_E_INVALID_ARGUMENT
 * (as in _bind and _run_outputs).
 * DEPZ_E_ENGINE_STALLED: the run was given up on and may still end: keep its
 * buffers (these, or the slot's bound ones) for the rest of the process. */
DEPZ_INFERENCE_API depz_status depz_engine_session_run(depz_engine_session *s, const depz_tensor_t *inputs,
                                                       size_t n_inputs, depz_tensor_t *outputs,
                                                       size_t n_outputs);
DEPZ_INFERENCE_API void depz_engine_session_release(depz_engine_session *s);
/* As depz_engine_open, with the engine's options (JSON object; NULL: none). */
DEPZ_INFERENCE_API depz_status depz_engine_open_with_options(const char *engine, const char *model_path,
                                                             const char *options_json, depz_engine_session **out);
/* What the session runs as (Python InferenceEngine.engine_info): the engine
 * vtable's running_info, or its default. */
DEPZ_INFERENCE_API depz_status depz_engine_session_running_info(const depz_engine_session *s,
                                                                depz_running_engine_info_t *out);
/* The runs worth making at once (the engine's slots), at least 1. */
DEPZ_INFERENCE_API depz_status depz_engine_session_parallel_runs(const depz_engine_session *s, int32_t *n);
/* Binds the caller's buffers to slot (0 .. parallel_runs-1) once; they stay
 * the caller's and must outlive the binding (a later bind replaces it). */
DEPZ_INFERENCE_API depz_status depz_engine_session_bind(depz_engine_session *s, int32_t slot,
                                                        const depz_tensor_t *inputs, size_t n_inputs,
                                                        depz_tensor_t *outputs, size_t n_outputs);
/* Runs a bound slot: no allocation in the library. Thread-safe across slots. */
DEPZ_INFERENCE_API depz_status depz_engine_session_run_bound(depz_engine_session *s, int32_t slot);
/* The session's outputs (what run and bind take, in this order): their
 * count, and each one's type, rank and shape (-1: free until a run; rank 0:
 * known only after a run; data NULL). An engine that lists no outputs: count 0, and
 * depz_engine_session_output DEPZ_E_INVALID_ARGUMENT. Python: the outputs
 * of the reference's engines (one: output_name, else the first). */
DEPZ_INFERENCE_API depz_status depz_engine_session_output_count(const depz_engine_session *s, size_t *n);
DEPZ_INFERENCE_API depz_status depz_engine_session_output(const depz_engine_session *s, size_t i,
                                                          depz_tensor_t *out);
/* The outputs of one run, in the library's memory, of the shapes the run
 * gave: what depz_engine_session_run_outputs returns. */
typedef struct depz_engine_outputs depz_engine_outputs;
/* One run whose outputs the library allocates, so that an output whose
 * shape the model leaves free until a run (a data-dependent dimension: -1
 * or rank 0 in depz_engine_session_output) comes back whole (Python
 * InferenceEngine.submit's array). Blocks; thread-safe as
 * depz_engine_session_run. An output that breaks the model's rule (empty,
 * or not of its declared rank and static dimensions) fails the run with
 * DEPZ_E_INTERNAL, details "shape" and "declared" (the reference's
 * checked_output); the session goes on. An engine without the vtable's
 * run_outputs: its outputs of output_at, each dimension known (else
 * DEPZ_E_NOT_IMPLEMENTED). *out: NULL on failure. */
DEPZ_INFERENCE_API depz_status depz_engine_session_run_outputs(depz_engine_session *s, const depz_tensor_t *inputs,
                                                               size_t n_inputs, depz_engine_outputs **out);
DEPZ_INFERENCE_API depz_status depz_engine_outputs_count(const depz_engine_outputs *o, size_t *n);
/* Output i: type, rank, shape and data (the handle's: valid until
 * depz_engine_outputs_release; size_bytes of them). */
DEPZ_INFERENCE_API depz_status depz_engine_outputs_at(const depz_engine_outputs *o, size_t i, depz_tensor_t *out);
DEPZ_INFERENCE_API void depz_engine_outputs_release(depz_engine_outputs *o);

/* ==== Extensions: an own model ============================================= */

/* A depth model of the program's: Python DepthInferenceBase (input_size,
 * warmup, set_intrinsics, submit + postprocess as one infer). It becomes an
 * inference like one of the catalog: the depth stage runs it. */
typedef struct {
  uint32_t struct_size;
  const char *slug;              /* the model's name; copied */
  const char *variant;           /* NULL: ""; copied */
  const char *engine;            /* the engine it runs on, for information; NULL: ""; copied */
  int32_t input_width, input_height;  /* 0, 0: any size */
  int32_t mono;                  /* a monocular model: infer gets right = NULL */
  int32_t outputs_depth;         /* infer writes depth in metres, not disparity */
  void *user;
  /* Once before the first frame. NULL: nothing. */
  depz_status (*warmup)(void *user);
  /* The canvas intrinsics, when they change. NULL: not needed. */
  depz_status (*set_intrinsics)(void *user, double fx, double fy, double cx, double cy);
  /* As depz_inference_infer. A stereo model given no right eye there gets right = NULL and
   * decides itself. Required. */
  depz_status (*infer)(void *user, const depz_image_t *left, const depz_image_t *right, float *out,
                       int32_t out_stride_bytes);
  /* The last reference went: free user. */
  void (*release)(void *user);
  /* Appended (struct_size). The runs its engine computes at once (Python:
   * InferenceBase.parallel_runs; depz_inference_info_t.max_concurrent_runs); 0: 1.
   * With the asynchronous four below it is the depth stage's parallel_runs: a
   * pipeline without pipeline_depth keeps max_concurrent_runs + 1 frames in flight,
   * as the reference. Without them (infer only) the stage runs one frame at a time,
   * whatever it says. */
  int32_t max_concurrent_runs;
  /* Appended (struct_size). depz_inference_engine_info (the library sets struct_size,
   * has_engine 0, "" and -1 before the call). NULL: has_engine 0 (Python
   * InferenceBase.engine_info's default: None). Called on the thread of
   * depz_inference_engine_info's caller, never during warmup, set_intrinsics or infer
   * of the same inference (the library holds the inference's lock). A failure status
   * fails the call with that status and the message the callback set (depz_error_set). */
  depz_status (*engine_info)(void *user, depz_running_engine_info_t *out);
  /* Appended (struct_size). The model's disparity ceiling, input pixels (Python
   * MAX_DISPARITY_PX); 0: no fixed ceiling or not known. A slug of the catalog takes the
   * catalog's instead (Python _catalog_fact): depz_inference_info_t.max_disparity_px. */
  double max_disparity_px;
  /* Appended (struct_size). The model's display name (Python InferenceBase.label;
   * depz_inference_info_t.label, depz_pipeline_info_t.model_label); NULL or "": the
   * default rule (depz_inference_info_t.label); copied (a longer one is cut to 127 bytes
   * where it is reported). */
  const char *label;
  /* Appended (struct_size). Asynchronous runs: the pipeline's path (frames in flight,
   * pipeline_depth). All four, or none (a partial set: depz_inference_create_custom
   * DEPZ_E_INVALID_ARGUMENT, details {"vtable": "submit,wait,complete,cancel",
   * "missing": [...]}). infer stays required either way: depz_inference_infer and a
   * model without the four use it.
   *
   * Every run that submit started (DEPZ_OK) ends with exactly one complete or exactly
   * one cancel, never both, never neither; a failing submit starts no run (*run is
   * ignored, neither follows). *run is the program's, opaque, may be NULL. Runs are
   * waited and completed in submit order (FIFO) and the frames come out in order.
   * release is called only after every run has ended. The library's thread that waits
   * and completes the runs is joined by the inference's last depz_inference_release;
   * one exception: a last release made on that thread itself (from complete or
   * cancel) cannot join it - the thread then ends the runs left, calls release and
   * ends on its own, after depz_inference_release has returned.
   *
   * submit (Python: InferenceBase.submit -> its future): on the pipeline's worker,
   * under the inference's lock (the model's controls as they are then; never at the
   * same time as warmup, set_intrinsics, engine_info or infer). Returns once the run
   * is queued, without waiting for its result; it may block only for the engine's own
   * admission. The library submits up to the pipeline's pipeline_depth frames (the
   * reference's: more than max_concurrent_runs when the program asks for it); a run
   * the engine cannot start yet waits in the program's queue, as the reference's
   * engines do. left / right: the library's copies of the canvases, valid until this
   * run's complete or cancel returns (right NULL for a mono model). A run uses the
   * intrinsics in force at its submit.
   *
   * wait (Python: the future's wait): on the library's run thread, not under the
   * lock; timeout_ms 0..N (never unbounded: a stop is seen between two waits).
   * DEPZ_OK: done; DEPZ_E_TIMEOUT: not yet; any other status: the run failed - the
   * frame fails with it (the message through depz_error_set), complete is not
   * called, the library calls cancel to end the run.
   *
   * complete (Python: future.result(), then postprocess): once, on the thread of
   * this run's wait, after wait gave DEPZ_OK: writes the map as infer does and ends
   * the run. A failure fails that frame only.
   *
   * wait and complete may overlap submit of a later run and the waits of the
   * library's other runs: the program must be safe for that.
   *
   * cancel (Python: the dropped future): ends a run whose frame was dropped (a seek,
   * a rebuild, stop) or whose wait failed; on the run thread, never at the same time
   * as wait or complete of the same run; no complete follows. */
  depz_status (*submit)(void *user, const depz_image_t *left, const depz_image_t *right, void **run);
  depz_status (*wait)(void *user, void *run, int32_t timeout_ms);
  depz_status (*complete)(void *user, void *run, float *out, int32_t out_stride_bytes);
  void (*cancel)(void *user, void *run);
  /* Appended (struct_size). What its depth is (DEPZ_DEPTH_OUTPUT_*; Python
   * DepthInferenceBase.DEPTH_OUTPUT): with outputs_depth, metres or an affine function of
   * the inverse depth (depz_pipeline_info_t.depth_scale_kind "relative", the fit of
   * depz_depth_stage_fit_scale). A slug of the catalog takes the catalog's instead (Python
   * _catalog_fact). Another value: depz_inference_create_custom DEPZ_E_INVALID_ARGUMENT. */
  depz_depth_output depth_output;
  /* Appended (struct_size). A metric model whose depth is metres only with the canvas's
   * focal length (set_intrinsics; Python DepthInferenceBase.METRIC_NEEDS_INTRINSICS): on a
   * canvas without one its depth is "relative" and the depth stage logs it once. */
  int32_t metric_needs_intrinsics;
  /* Appended (struct_size). The model's controls (Python: the model's ControlOwner
   * controls / control_get / control_set): the depth stage's DEPZ_SCOPE_INFERENCE,
   * depz_inference_control_set_*, and the scale of a monocular model (its depth_scale /
   * depth_offset: depz_depth_stage_fit_scale, _reset_scale).
   * - control_count / control_at: both or neither (a partial pair:
   *   depz_inference_create_custom DEPZ_E_INVALID_ARGUMENT, details {"vtable":
   *   "control_count,control_at", "missing": [...]}). The declarations (all but the value)
   *   are read once, at depz_inference_create_custom, and are the inference's for its
   *   life; control_at gives the current value (has_value) at every read. A declaration
   *   the library cannot take (no name, two of one name, an unknown type, an enum
   *   without members): DEPZ_E_INVALID_ARGUMENT there, details {"control": name}.
   *   control_count has no status: one that fails sets its error with depz_error_set
   *   (create then fails with it).
   * - control_enum_member: member i (< enum_count) of an enum control; required when
   *   one is listed (else DEPZ_E_INVALID_ARGUMENT at create).
   * - control_set_number / control_set_text: the value after the library's coercion
   *   (the declaration's range, grid, members: the reference's ControlOwner._coerce), a
   *   number, or a text for an enum of words. A status other than DEPZ_OK refuses it
   *   (the message through depz_error_set). NULL: every control is read-only.
   * Each is called under the inference's lock, never at the same time as warmup,
   * set_intrinsics, infer, submit or engine_info: a value set lands between two runs.
   * A run applies the values in force at its submit (or infer); a model that reads
   * them later (its complete) says which with complete_with_scale, else its depth is
   * not used for the fit if they changed meanwhile. NULL: no controls. */
  size_t (*control_count)(void *user);
  depz_status (*control_at)(void *user, size_t i, depz_control_t *out);
  depz_status (*control_enum_member)(void *user, const char *name, size_t i, depz_enum_member_t *out);
  depz_status (*control_set_number)(void *user, const char *name, double value);
  depz_status (*control_set_text)(void *user, const char *name, const char *value);
  /* Appended (struct_size). For a model that applies its depth_scale / depth_offset in
   * complete (Python: postprocess) and not as they were at the submit: called in place of
   * complete, by its rules, and also gives the two values this map was made with, so that
   * depz_depth_stage_fit_scale can use it when they changed while the run was in flight.
   * Left as they come (NaN): not known, as after complete. Needs submit, wait, complete and
   * cancel (without them it is not called). NULL: complete. */
  depz_status (*complete_with_scale)(void *user, void *run, float *out, int32_t out_stride_bytes,
                                     double *depth_scale, double *depth_offset);
} depz_model_vtable_t;

DEPZ_INFERENCE_API depz_status depz_inference_create_custom(depz_context *ctx, const depz_model_vtable_t *vt,
                                                            depz_inference **out);

/* ==== Preparing ahead and the self-check ====================================
 * What the command `depz-camera prepare` and `depz-camera check` call. */

/* What to prepare. Zero-filled (struct_size set): what is recommended on this computer. */
typedef struct {
  uint32_t struct_size;
  const char *model;             /* a model of the catalog; NULL: the recommended one of the engine on this
                                    computer (depz_model_default), else the catalog's for two eyes */
  const char *variant;           /* NULL: the model's recommended variant, else its only one */
  const char *engine;            /* NULL: the first that runs the model here, as depz_inference_create */
  int32_t in_w, in_h;            /* the model input; 0, 0: the variant's own size */
  const char *accept_licenses;   /* the licences of engine packs the person accepted, comma-separated:
                                    "nvidia,rockchip"; NULL: none. The library never accepts one itself */
  const char *engines_dir;       /* where a missing pack is installed; NULL: the shared engines directory */
  const char *index_mirror;      /* as depz_engines_options_t's */
} depz_prepare_options_t;
static inline void depz_prepare_options_init(depz_prepare_options_t *o) {
  memset(o, 0, sizeof *o);
  o->struct_size = (uint32_t)sizeof *o;
}

/* What was prepared. */
typedef struct {
  uint32_t struct_size;
  char model[48];
  char variant[48];
  char engine[48];               /* "" for a classical matcher: it needs none */
  int32_t in_w, in_h;            /* 0, 0: any size (a classical matcher) */
  char installed_pack[48];       /* the engine pack this call installed; "" when none was missing */
  char licence[64];              /* the model's licence and where its text is, as depz_model_info_t: the */
  char licence_url[256];         /* download itself is the model alone */
} depz_prepared_t;

/* Does now what the first start with a model would do, so that the start itself needs no network and
 * no waiting: installs the engine's pack when it is missing (depz_engines_install), downloads the
 * model (depz_model_download), creates it on the engine once (depz_inference_create: a TensorRT plan
 * is built and kept) and frees it. Blocks, up to minutes. All there already: a second or two, no network.
 * An unknown model or one the engine does not run is refused before anything is downloaded. A pack
 * whose licence is not in accept_licenses is refused as by depz_engines_install: DEPZ_E_INVALID_ARGUMENT,
 * details {"component", "licence", "url"}. progress (NULL: the context's function): the steps
 * DEPZ_PROGRESS_STEP_ENGINES, _DOWNLOAD and _PREPARE, those that are needed; nonzero cancels
 * (DEPZ_E_ABORTED; what came of a download stays for the next call). options NULL: the defaults. */
DEPZ_INFERENCE_API depz_status depz_prepare_model(depz_context *ctx, const depz_prepare_options_t *options,
                                                  depz_progress_event_fn progress, void *user, depz_prepared_t *out);

/* What one look of the self-check found. */
typedef int32_t depz_check_status;
enum {
  DEPZ_CHECK_OK = 0,
  DEPZ_CHECK_INFO = 1,           /* a fact, neither good nor bad */
  DEPZ_CHECK_WARN = 2,           /* something does not work or may not; the rest does */
  DEPZ_CHECK_FAIL = 3            /* the SDK cannot do its work here until this is repaired */
};
typedef struct {
  uint32_t struct_size;
  const char *expect_engine;     /* the engine this installation is for ("rknn", "tensorrt", "cuda", "cpu",
                                    "openvino", "mnn", "dml", "coreml", "migraphx") or an engine's slug; NULL: the
                                    board's own, else any. Not there: a failure */
  depz_switch camera_scan;       /* ask what each attached camera is (its identity); DEPZ_SWITCH_OFF: list
                                    them only; default on */
} depz_check_options_t;
static inline void depz_check_options_init(depz_check_options_t *o) {
  memset(o, 0, sizeof *o);
  o->struct_size = (uint32_t)sizeof *o;
}

/* One line of the report. The texts are UTF-8, never NULL ("" when there is none) and live as long as
 * the report. */
typedef struct {
  uint32_t struct_size;
  depz_check_status status;
  const char *id;                /* what was looked at: "host", "engines", "engine_expected", "gpu_engine",
                                    "npu_runtime", "npu_driver", "stand_in_camera", "cameras",
                                    "camera_identity", "camera_not_listed", "camera_access", "camera_rule",
                                    "camera_scan", "model_cache", "disk" */
  const char *code;              /* which case of it, for programs: "no_permission"; "" when there is one only */
  const char *message;           /* a sentence for people */
  const char *fix;               /* the one command that repairs it, or what to do; "" when nothing is wrong */
} depz_check_item_t;

typedef struct depz_check_report depz_check_report;

/* Looks at this computer: what is installed for the SDK, what is missing, and what repairs it. Writes
 * nothing, uses no network, opens no camera's stream; of a camera it reads the identity only and changes
 * nothing in it. Blocks a few seconds at most. What is wrong is in the report, not in the status:
 * DEPZ_OK whenever the look itself succeeded. options NULL: the defaults. */
DEPZ_INFERENCE_API depz_status depz_check(depz_context *ctx, const depz_check_options_t *options,
                                          depz_check_report **out);
DEPZ_INFERENCE_API depz_status depz_check_report_count(const depz_check_report *r, size_t *n);
DEPZ_INFERENCE_API depz_status depz_check_report_at(const depz_check_report *r, size_t i, depz_check_item_t *out);
/* The whole report as JSON: {"schema": "depz.check/1", "ok" (no item failed), "versions", "host",
 * "device", "engines", "cameras", "model_cache", "checks": [{"id", "status": "ok" | "info" | "warn" |
 * "fail", "message", "fix", "code"}]} (fix and code left out when there is none). Buffer rule as
 * depz_last_error_details. */
DEPZ_INFERENCE_API depz_status depz_check_report_json(const depz_check_report *r, char *buf, size_t cap,
                                                      size_t *needed);
DEPZ_INFERENCE_API void depz_check_report_release(depz_check_report *r);

#ifdef __cplusplus
}
#endif

#endif /* DEPZ_INFERENCE_H */
