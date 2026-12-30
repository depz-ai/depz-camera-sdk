// SPDX-License-Identifier: Apache-2.0
//
// camera-resolve's open_failures (contracts/cameras/resolve.json; the reference's
// PlatformBackend.open_stream and explain_open_error, tools/camera_listing/
// make_resolve_vectors.py): what a capture stream's refused open raises, against the
// native refusals each system's open throws - errno_open_refusal (Linux's V4L2 open)
// and windows_open_refusal / windows_busy_refusal / video_input_at (Windows' Media
// Foundation open). The camera's mode is the generator's: varius' first mode.
//
// The capture library differs: FFmpeg's error (an errno, a text, Windows' winerror and
// DirectShow's filter) is what the reference reads; native reads the system's own
// (V4L2's errno, Media Foundation's HRESULT). A vector is put to native as the system
// would give it: the errno as it is; on Windows the HRESULT FFmpeg's text or winerror
// carries, E_ACCESSDENIED for an access refused (the text, or the filter's bind denied),
// and Media Foundation's generic start failure for the rest. Compared: the code, the
// message up to its last parenthesis (the library's own words: contracts/cameras/
// resolve.json's about), the details (an hresult the reference could not read, null,
// is any number natively). Not compared (counted as skipped, with why): what native
// never sees - FFmpeg's errors without an errno on Linux, an errno without an HRESULT
// on Windows. On macOS AVFoundation gives no errno at all: native's open says "did not open"
// as FFmpeg's I/O error does (avf::open_refusal, errno 5), so that vector is compared; of a
// vector with another errno only what native has of its own is: the one of a busy camera
// (EBUSY) the same but for that number. A permission refused, a camera gone and a mode not
// offered are found before the open there, with details of their own (unit_avf_rules:
// access_refusal, mode_refusal; avf_stream.mm's camera_not_found), and there is no refusal for
// want of USB bandwidth: skipped.
#include <depz/depz.h>

#include <regex>
#include <string>

#include "cameras/camera_specs.hpp"
#include "common/abi.hpp"
#include "parity.hpp"
#include "platform/avf_rules.hpp"
#include "platform/capture_stream.hpp"
#include "platform/windows_enum.hpp"
#include "platform/windows_mf.hpp"

namespace depz::parity {

namespace {

using depz::detail::DepzError;

// The message without its last parenthesis (the capture library's words, which may hold
// parentheses of their own: "(COMError(-2147024891 (0x80070005), ...))").
std::string before_quote(const std::string &m) {
  if (m.empty() || m.back() != ')') return m;
  int depth = 0;
  for (size_t i = m.size(); i-- > 0;) {
    if (m[i] == ')') depth++;
    if (m[i] == '(' && --depth == 0) return i > 0 && m[i - 1] == ' ' ? m.substr(0, i - 1) : m.substr(0, i);
  }
  return m;
}

json got_of(const DepzError &e) {
  return json{{"code", depz_status_name(e.code())}, {"message", e.what()}, {"details", json::parse(e.details())}};
}

// What the Windows open of a vector throws (see the top).
DepzError windows_open(const std::string &os_id, const json &failure, std::string &stand_in) {
  std::vector<depz::platform::win::VideoInput> inputs;
  for (const json &n : failure.at("dshow").at("names")) inputs.push_back({n.get<std::string>(), ""});
  try {
    (void)depz::platform::win::video_input_at(os_id, inputs);
  } catch (const DepzError &e) {
    return e;
  }
  const std::string text = failure.at("text").get<std::string>();
  uint32_t hr = 0;
  std::smatch m;
  if (!failure.at("winerror").is_null()) {
    hr = 0x80070000u | (failure.at("winerror").get<uint32_t>() & 0xFFFFu);  // HRESULT_FROM_WIN32
  } else if (std::regex_search(text, m, std::regex("0x([0-9A-Fa-f]{8})"))) {
    hr = static_cast<uint32_t>(std::stoul(m[1].str(), nullptr, 16));
  } else if (text.find("Access is denied") != std::string::npos || failure.at("dshow").at("bind") == "denied") {
    hr = depz::platform::win::kEAccessDenied;
  } else {
    hr = depz::platform::win::kHwMftFailedStartStreaming;  // the reference read none
    stand_in = "hresult";
  }
  if (auto refusal = depz::platform::win::windows_open_refusal(os_id, hr, "MFCreateDeviceSource")) return *refusal;
  return depz::platform::win::windows_busy_refusal(os_id, hr, "MFCreateDeviceSource", 3);
}

}  // namespace

void run_open_failures(const json &doc, Result &r) {
  const depz::cameras::FamilyData *varius = depz::cameras::spec_by_camera_family("varius");
  if (varius == nullptr || varius->n_modes == 0) {
    r.failed++;
    r.failures.push_back("open_failures: no varius modes");
    return;
  }
  const depz::cameras::ModeData &mode = varius->modes[0];
  size_t no_errno = 0, no_hresult = 0, macos = 0;
  for (const json &v : doc.at("open_failures")) {
    const std::string sys = v.at("system").get<std::string>();
    const std::string what = "open_failures " + sys + ": " + v.at("what").get<std::string>();
    const json &failure = v.at("failure");
    const json &want = v.at("error");
    const std::string os_id = v.at("os_id").get<std::string>();
    std::string stand_in;
    json got;
    if (sys == "macos") {
      const std::string name = failure.at("errno").get<std::string>();
      if (name != "EIO" && name != "EBUSY") {
        macos++;
        continue;
      }
      const depz::platform::avf::Refusal refused = depz::platform::avf::open_refusal(os_id, failure.at("text"));
      got = json{{"code", depz_status_name(refused.code)}, {"message", refused.message}, {"details", json::parse(refused.details)}};
      if (name == "EBUSY" && got["details"]["errno"] == 5) got["details"]["errno"] = failure.at("errno_number");
    } else if (sys == "linux") {
      if (failure.at("errno_number").is_null()) {
        no_errno++;
        continue;
      }
      const int err = failure.at("errno_number").get<int>();
      depz::platform::StreamRequest req{os_id, mode.fourcc, mode.width, mode.height, mode.fps, "", mode.slug};
      got = got_of(depz::platform::errno_open_refusal(
          req, err, 1, "[Errno " + std::to_string(err) + "] " + failure.at("text").get<std::string>()));
    } else if (sys == "windows") {
      const bool has_hr = !failure.at("winerror").is_null() ||
                          std::regex_search(failure.at("text").get<std::string>(), std::regex("0x[0-9A-Fa-f]{8}"));
      if (!failure.at("errno").is_null() && failure.at("errno") != "EIO" && !has_hr) {
        no_hresult++;  // an errno of its own (EACCES): Media Foundation gives an HRESULT
        continue;
      }
      got = got_of(windows_open(os_id, failure, stand_in));
    } else {
      r.failed++;
      r.failures.push_back(what + ": a system the harness does not know");
      continue;
    }
    std::string why;
    json got_details = got.at("details"), want_details = want.at("details");
    if (!stand_in.empty() && want_details.contains(stand_in) && want_details.at(stand_in).is_null() &&
        got_details.contains(stand_in) && got_details.at(stand_in).is_number())
      got_details[stand_in] = nullptr;
    if (got.at("code") != want.at("code")) why = "code " + got.at("code").dump() + " != " + want.at("code").dump();
    else if (before_quote(got.at("message").get<std::string>()) != before_quote(want.at("message").get<std::string>()))
      why = "message " + got.at("message").dump() + " != " + want.at("message").dump();
    else if (got_details != want_details)
      why = "details " + got.at("details").dump() + " != " + want_details.dump();
    if (why.empty()) {
      r.passed++;
    } else {
      r.failed++;
      r.failures.push_back(what + ": " + why);
    }
  }
  if (no_errno)
    r.notes.push_back("open_failures: " + std::to_string(no_errno) +
                      " Linux error(s) without an errno not compared (FFmpeg's; V4L2 always gives one)");
  if (no_hresult)
    r.notes.push_back("open_failures: " + std::to_string(no_hresult) +
                      " Windows errno(s) without an HRESULT not compared (Media Foundation always gives one)");
  if (macos)
    r.notes.push_back("open_failures: " + std::to_string(macos) +
                      " macOS vector(s) not compared (an errno AVFoundation never gives: unit_avf_rules has its own refusals)");
  r.skipped += no_errno + no_hresult + macos;
}

}  // namespace depz::parity
