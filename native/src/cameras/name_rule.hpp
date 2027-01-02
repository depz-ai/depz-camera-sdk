// SPDX-License-Identifier: Apache-2.0
//
// The DEPZ name rule (open: the open build enumerates
// cameras): which attached device is a DEPZ camera and what kind, from the
// FORM of its USB name and USB serial number, never from its product id. The ONE
// function every caller asks; the same rule is in depz_camera_metadata_codec._identity. Its
// constants are generated (name_rule.inc, by scripts/export_contracts.py). The calibration a name carries
// (its word) is
// read by the closed calibration part, not here.
//
// Texts are UTF-8. Python works on code points; so does this port where it
// matters (lengths, the character classes). Letter case is folded for ASCII
// only (Python's str.lower / upper fold any letter: a non-ASCII letter in a
// serial word compares case-sensitively here).
//
// Internal C++ (not the C ABI).
#pragma once

#include <optional>
#include <string>
#include <string_view>
#include <utility>

namespace depz::cameras {

using OptText = std::optional<std::string>;

// read_name: one camera name as a system hands it over.
struct NameReading {
  std::string status;  // "ok", "cut", "stale", "not-a-name"
  std::string name;    // without a " (vid:pid)" or " (V4L2)" tail
  OptText family_word, model, serial_word, serial_base, crc, word;
  std::optional<int> firmware, number, format;
};
NameReading read_name(std::string_view text, const OptText &usb_serial = std::nullopt);

// camera_identity: which camera a USB device is (FORMAT.md 9), from what the
// system gives of it - each value none when not given; a system with one name
// only passes it as the product string. Of the interface and the product
// string the one that is a DEPZ name is judged (old firmware may leave one of
// them generic, "PC Camera", and carry its name in the other only).
struct CameraIdentity {
  std::string kind;    // "current" | "legacy" | "unrecognised" | "unknown"
  std::string reason;  // current: "name" | "invalid-serial" | "wrong-product-id"; legacy: "legacy";
                       // unrecognised: "not-of-the-scheme"; unknown: "recovery-mode" | "other-vendor" |
                       // "not-a-depz-name"
  std::string name;    // the string judged, without what a system hangs on it ("" when none)
  OptText serial;      // bare; never for kind "unknown"
  OptText display_name, family_word, camera_family, usb_serial;
  OptText vid, pid;  // lower-case hex
  OptText expected_pid;  // "wrong-product-id": the serial's model's product id
};
CameraIdentity camera_identity(const OptText &vid, const OptText &pid, const OptText &interface_string,
                               const OptText &product_string, const OptText &usb_serial = std::nullopt);

// The scheme number the camera names: its USB serial number's, else its name's.
std::optional<int> record_format(std::string_view label, const OptText &usb_serial);
// The firmware number F the camera names, likewise (CameraInfo.firmware); none for a name
// that carries none (the maker's firmware, an old one).
std::optional<int> record_firmware(std::string_view label, const OptText &usb_serial);
// The schemes this SDK reads (camera_info._USABLE_FORMATS).
bool is_usable_scheme(int scheme) noexcept;

// (serial word, crc) of "<serial>-<F>-<N>-<V>-<crc>"; another form: (text, none).
std::pair<std::string, OptText> split_usb_serial_number(std::string_view text);
// (serial, F, N, V) of "<serial>-<F>-<N>-<V>" (a USB serial number too).
struct SerialWord {
  std::string serial;
  std::optional<int> firmware, number, format;
};
SerialWord split_serial_word(std::string_view word);

// Python's str.strip() (no argument) and an ASCII str.lower() (see above), for the
// listing's matching (platform/camera_listing.cpp).
std::string_view strip_text(std::string_view s);
std::string lower_text(std::string_view s);

// The name rule's own constants.

}  // namespace depz::cameras
