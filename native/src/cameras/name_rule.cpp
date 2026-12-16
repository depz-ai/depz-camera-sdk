// SPDX-License-Identifier: Apache-2.0
//
// The DEPZ name rule: name_rule.hpp. Each function names its reference.
#include "cameras/name_rule.hpp"

#include <cstddef>
#include <cstdint>
#include <vector>

#include "cameras/camera_models.hpp"

namespace depz::cameras {

namespace {

struct DenseRange {
  uint32_t first, last;
};

// An old name's first word (upper case) and the camera family it names (none: no family of today).
struct LegacyFamilyWord {
  const char *word, *family;
};

#include "cameras/name_rule.inc"

// ---- text as Python sees it: code points ------------------------------------------

// The code points of a UTF-8 text; a byte that starts no valid sequence is U+FFFD.
std::vector<uint32_t> code_points(std::string_view s) {
  std::vector<uint32_t> out;
  out.reserve(s.size());
  for (size_t i = 0; i < s.size();) {
    const auto c = static_cast<unsigned char>(s[i]);
    int n = 0;
    uint32_t cp = 0;
    if (c < 0x80) {
      out.push_back(c);
      i++;
      continue;
    }
    if (c >= 0xC2 && c <= 0xDF) n = 1, cp = c & 0x1F;
    else if (c >= 0xE0 && c <= 0xEF) n = 2, cp = c & 0x0F;
    else if (c >= 0xF0 && c <= 0xF4) n = 3, cp = c & 0x07;
    bool ok = n > 0 && i + static_cast<size_t>(n) < s.size();
    for (int k = 1; ok && k <= n; k++) {
      const auto d = static_cast<unsigned char>(s[i + static_cast<size_t>(k)]);
      if ((d & 0xC0) != 0x80) ok = false;
      else cp = (cp << 6) | (d & 0x3F);
    }
    if (ok && ((n == 2 && cp < 0x800) || (n == 3 && (cp < 0x10000 || cp > 0x10FFFF)) || (cp >= 0xD800 && cp <= 0xDFFF)))
      ok = false;
    if (!ok) {
      out.push_back(0xFFFD);
      i++;
      continue;
    }
    out.push_back(cp);
    i += static_cast<size_t>(n) + 1;
  }
  return out;
}

size_t length(std::string_view s) { return code_points(s).size(); }

bool is_ascii(std::string_view s) {
  for (char c : s)
    if (static_cast<unsigned char>(c) >= 0x80) return false;
  return true;
}

bool is_digit(char c) { return c >= '0' && c <= '9'; }
bool is_hex(char c) { return is_digit(c) || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F'); }
bool is_alnum(char c) { return is_digit(c) || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'); }

std::string ascii_lower(std::string_view s) {
  std::string out(s);
  for (char &c : out)
    if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
  return out;
}

// What a system may hang onto a string it hands over (depz_camera_metadata_codec's LABEL_JUNK).
bool is_junk(char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == '\0'; }

std::string_view rstrip_junk(std::string_view s) {
  while (!s.empty() && is_junk(s.back())) s.remove_suffix(1);
  return s;
}

std::string_view strip_junk(std::string_view s) {
  s = rstrip_junk(s);
  while (!s.empty() && is_junk(s.front())) s.remove_prefix(1);
  return s;
}

// Python's str.isspace, by code point.
bool is_py_space(uint32_t c) {
  return (c >= 0x09 && c <= 0x0D) || (c >= 0x1C && c <= 0x20) || c == 0x85 || c == 0xA0 || c == 0x1680 ||
         (c >= 0x2000 && c <= 0x200A) || c == 0x2028 || c == 0x2029 || c == 0x202F || c == 0x205F || c == 0x3000;
}

// The UTF-8 length of the code point that starts at s[i] (1 for a stray byte).
size_t cp_bytes(std::string_view s, size_t i) {
  const auto c = static_cast<unsigned char>(s[i]);
  const size_t n = c < 0x80 ? 1 : c >= 0xF0 ? 4 : c >= 0xE0 ? 3 : c >= 0xC0 ? 2 : 1;
  return i + n <= s.size() ? n : 1;
}

// Python's str.strip() (no argument): white space at both ends.
std::string_view py_strip(std::string_view s) {
  for (;;) {
    if (s.empty()) return s;
    const size_t n = cp_bytes(s, 0);
    const auto cps = code_points(s.substr(0, n));
    if (cps.size() != 1 || !is_py_space(cps[0])) break;
    s.remove_prefix(n);
  }
  for (;;) {
    if (s.empty()) return s;
    size_t start = s.size() - 1;
    while (start > 0 && (static_cast<unsigned char>(s[start]) & 0xC0) == 0x80 && s.size() - start < 4) start--;
    const auto cps = code_points(s.substr(start));
    if (cps.size() != 1 || !is_py_space(cps[0])) break;
    s.remove_suffix(s.size() - start);
  }
  return s;
}

// text.split(" ") of Python: every space splits, empty words included.
std::vector<std::string_view> split_spaces(std::string_view s) {
  std::vector<std::string_view> out;
  size_t from = 0;
  for (;;) {
    const size_t at = s.find(' ', from);
    if (at == std::string_view::npos) {
      out.push_back(s.substr(from));
      return out;
    }
    out.push_back(s.substr(from, at - from));
    from = at + 1;
  }
}

std::string join_spaces(const std::vector<std::string_view> &words, size_t first, size_t end) {
  std::string out;
  for (size_t i = first; i < end; i++) {
    if (i > first) out += ' ';
    out += words[i];
  }
  return out;
}

bool ends_with(std::string_view s, std::string_view tail) {
  return s.size() >= tail.size() && s.substr(s.size() - tail.size()) == tail;
}

// _F "0|[1-9][0-9]?", _N / _V "0|[1-9][0-9]{0,2}".
bool is_number_field(std::string_view s, size_t max_digits) {
  if (s == "0") return true;
  if (s.empty() || s.size() > max_digits || s[0] < '1' || s[0] > '9') return false;
  for (char c : s)
    if (!is_digit(c)) return false;
  return true;
}

// Python's "." of a regular expression: any character but a line feed.
bool no_line_feed(std::string_view s) { return s.find('\n') == std::string_view::npos; }

// The last n hyphen-separated fields of s and what is before them; none when
// s has fewer than n hyphens.
std::optional<std::vector<std::string_view>> rsplit_hyphens(std::string_view s, size_t n) {
  std::vector<std::string_view> fields(n + 1);
  size_t end = s.size();
  for (size_t k = n; k >= 1; k--) {
    const size_t at = s.rfind('-', end == 0 ? 0 : end - 1);
    if (at == std::string_view::npos || end == 0) return std::nullopt;
    fields[k] = s.substr(at + 1, end - at - 1);
    end = at;
  }
  fields[0] = s.substr(0, end);
  return fields;
}

// _usb_id: "1bcf" from "1bcf", "1BCF", "0x1bcf"; none when not a 16-bit id in hex.
OptText usb_id(const OptText &value) {
  if (!value) return std::nullopt;
  std::string t = ascii_lower(*value);
  if (t.rfind("0x", 0) == 0) t.erase(0, 2);
  if (t.size() != 4) return std::nullopt;
  for (char c : t)
    if (!is_hex(c)) return std::nullopt;
  return t;
}

// _split_tail: (name, vid, pid) without a trailing " (V4L2)" or " (hhhh:hhhh)".
struct Tail {
  std::string_view name;
  OptText vid, pid;
};
Tail split_tail(std::string_view text) {
  if (ends_with(text, " (V4L2)")) return {text.substr(0, text.size() - 7), std::nullopt, std::nullopt};
  if (text.size() >= 12) {
    const std::string_view t = text.substr(text.size() - 12);  // " (hhhh:hhhh)"
    bool ok = t[0] == ' ' && t[1] == '(' && t[6] == ':' && t[11] == ')';
    for (size_t i : {2, 3, 4, 5, 7, 8, 9, 10}) ok = ok && is_hex(t[i]);
    if (ok)
      return {text.substr(0, text.size() - 12), ascii_lower(t.substr(2, 4)), ascii_lower(t.substr(7, 4))};
  }
  return {text, std::nullopt, std::nullopt};
}

// is_word: one or more characters of the dense alphabet (a calibration word).
bool is_word(std::string_view w) {
  const auto cps = code_points(w);
  if (cps.empty()) return false;
  for (uint32_t c : cps) {
    bool in = false;
    for (const DenseRange &r : kDenseRanges) in = in || (c >= r.first && c <= r.last);
    if (!in) return false;
  }
  return true;
}

bool is_name_family_word(std::string_view model) {
  for (const char *w : kNameFamilyWords)
    if (model == w) return true;
  return false;
}

// LEGACY_FAMILY_WORDS's entry of words[0].upper(), or none. Python's upper() also
// turns the dotless i and the long s into ASCII letters; no other character becomes
// one of the words' letters.
const LegacyFamilyWord *legacy_family_word(std::string_view word) {
  std::string up;
  for (uint32_t c : code_points(word)) {
    if (c == 0x0131) c = 'I';
    else if (c == 0x017F) c = 'S';
    if (c >= 'a' && c <= 'z') c = c - 'a' + 'A';
    if (c >= 0x80) return nullptr;
    up += static_cast<char>(c);
  }
  for (const LegacyFamilyWord &w : kLegacyFamilyWords)
    if (up == w.word) return &w;
  return nullptr;
}

bool is_isp_pid(std::string_view pid) {
  for (const char *p : kIspPids)
    if (pid == p) return true;
  return false;
}

OptText family_of(std::string_view serial) {
  const CameraModel *m = camera_model_of_serial(serial);
  return m ? OptText(m->camera_family) : std::nullopt;
}

// _depz_words: the words of a name that reads as a DEPZ camera's, without "DEPZ".
std::optional<std::vector<std::string_view>> depz_words(std::string_view text) {
  std::vector<std::string_view> words = split_spaces(text);
  for (std::string_view w : words)
    if (w.empty()) return std::nullopt;
  if (words[0] == kNamePrefix) words.erase(words.begin());
  else if (legacy_family_word(words[0]) == nullptr) return std::nullopt;
  if (words.size() < 2) return std::nullopt;
  return words;
}

// _LEGACY_SERIAL_RE "[A-Za-z0-9]{4,32}" in full.
bool is_legacy_serial(std::string_view w) {
  if (w.size() < 4 || w.size() > 32) return false;
  for (char c : w)
    if (!is_alnum(c)) return false;
  return true;
}

// depz_camera_metadata_codec._identity._SERIAL_START_RE "[A-Za-z0-9]{4,32}(?=-|$)", matched at the start.
OptText serial_start(std::string_view text) {
  size_t run = 0;
  while (run < text.size() && is_alnum(text[run])) run++;
  if (run < 4 || run > 32) return std::nullopt;
  const bool end_ok = run == text.size() || text[run] == '-' || (text[run] == '\n' && run + 1 == text.size());
  return end_ok ? OptText(std::string(text.substr(0, run))) : std::nullopt;
}

}  // namespace

const char *name_prefix() noexcept { return kNamePrefix; }

bool is_usable_scheme(int scheme) noexcept {
  for (int s : kUsableSchemes)
    if (s == scheme) return true;
  return false;
}

std::pair<std::string, OptText> split_usb_serial_number(std::string_view text) {
  const auto f = rsplit_hyphens(text, 4);
  if (f && !(*f)[0].empty() && no_line_feed((*f)[0]) && is_number_field((*f)[1], 2) &&
      is_number_field((*f)[2], 3) && is_number_field((*f)[3], 3) && (*f)[4].size() == 4 && is_hex((*f)[4][0]) &&
      is_hex((*f)[4][1]) && is_hex((*f)[4][2]) && is_hex((*f)[4][3]))
    return {std::string(text.substr(0, text.size() - 5)), ascii_lower((*f)[4])};
  return {std::string(text), std::nullopt};
}

SerialWord split_serial_word(std::string_view word_in) {
  const std::string word = split_usb_serial_number(word_in).first;
  const auto f = rsplit_hyphens(word, 3);
  if (f && !(*f)[0].empty() && no_line_feed((*f)[0]) && is_number_field((*f)[1], 2) &&
      is_number_field((*f)[2], 3) && is_number_field((*f)[3], 3))
    return {std::string((*f)[0]), std::stoi(std::string((*f)[1])), std::stoi(std::string((*f)[2])),
            std::stoi(std::string((*f)[3]))};
  return {word, std::nullopt, std::nullopt, std::nullopt};
}

// depz_camera_metadata_codec.codec.read_name
NameReading read_name(std::string_view text_in, const OptText &usb_serial) {
  const std::string_view text = rstrip_junk(text_in);
  const std::string_view name = split_tail(text).name;
  NameReading out;
  out.status = "not-a-name";
  out.name = std::string(name);
  std::vector<std::string_view> words = split_spaces(name);
  if (words.size() >= 4 && is_word(words.back())) {
    out.word = std::string(words.back());
    words.pop_back();
  }
  const std::string model = words.size() >= 2 ? join_spaces(words, 1, words.size() - 1) : std::string();
  if (words.size() < 3 || words[0] != kNamePrefix || !is_name_family_word(model)) return out;
  const std::string_view last = words.back();
  const auto [word, crc] = split_usb_serial_number(last);
  if (crc && length(last) <= kSerialMax) {
    const SerialWord sw = split_serial_word(word);
    out.status = "ok";
    out.family_word = model;
    out.model = family_of(sw.serial);
    out.serial_word = word;
    out.serial_base = sw.serial;
    out.firmware = sw.firmware;
    out.number = sw.number;
    out.format = sw.format;
    out.crc = crc;
    if (usb_serial && !usb_serial->empty()) {
      const auto [uword, ucrc] = split_usb_serial_number(strip_junk(*usb_serial));
      if (ucrc && (ascii_lower(uword) != ascii_lower(word) || *ucrc != *crc)) out.status = "stale";
    }
    return out;
  }
  // the first 31 bytes of a name: "DEPZ <Model> <serial>-<F>-<N>" and the start of what follows
  std::vector<std::string_view> fields;
  for (size_t from = 0;;) {
    const size_t at = last.find('-', from);
    fields.push_back(last.substr(from, at == std::string_view::npos ? std::string_view::npos : at - from));
    if (at == std::string_view::npos) break;
    from = at + 1;
  }
  auto all_of = [](std::string_view s, size_t max, bool (*ok)(char)) {
    if (s.size() > max) return false;
    for (char c : s)
      if (!ok(c)) return false;
    return true;
  };
  const size_t n0 = fields.empty() ? 0 : length(fields[0]);
  if (out.word || name.size() != kNameShown || fields.size() < 3 || fields.size() > 5 || n0 < 1 || n0 > 11 ||
      !is_number_field(fields[1], 2) || !is_number_field(fields[2], 3) ||
      (fields.size() > 3 && !all_of(fields[3], 3, is_digit)) ||
      (fields.size() == 5 && !(is_number_field(fields[3], 3) && all_of(fields[4], 3, is_hex))))
    return out;
  out.status = "cut";
  out.family_word = model;
  out.model = family_of(fields[0]);
  out.serial_base = std::string(fields[0]);
  out.firmware = std::stoi(std::string(fields[1]));
  out.number = std::stoi(std::string(fields[2]));
  return out;
}

namespace {

// depz_camera_metadata_codec._identity._is_depz_name
bool is_depz_name(const OptText &s) {
  if (!s) return false;
  const std::string_view text = rstrip_junk(*s);
  if (text.empty()) return false;
  const std::string status = read_name(text).status;
  return status == "ok" || status == "cut" || depz_words(text).has_value();
}

// depz_camera_metadata_codec._identity._name_string
std::string name_string(const OptText &interface_string, const OptText &product_string) {
  if (is_depz_name(interface_string)) return *interface_string;
  if (is_depz_name(product_string)) return *product_string;
  if (interface_string && !interface_string->empty()) return *interface_string;
  return product_string.value_or(std::string());
}

// depz_camera_metadata_codec._identity._shown_serial
OptText shown_serial(std::string_view usb, std::string_view name) {
  const SerialWord u = split_serial_word(usb);
  if (u.number) return u.serial;
  std::vector<std::string_view> words;
  for (std::string_view w : split_spaces(name))
    if (!w.empty() && is_ascii(w)) words.push_back(w);
  for (std::string_view t : {usb, words.size() > 1 ? words.back() : std::string_view()})
    if (OptText m = serial_start(t)) return m;
  return std::nullopt;
}

}  // namespace

// depz_camera_metadata_codec.codec.camera_identity
CameraIdentity camera_identity(const OptText &vid, const OptText &pid, const OptText &interface_string,
                               const OptText &product_string, const OptText &usb_serial) {
  const std::string chosen = name_string(interface_string, product_string);
  const Tail t = split_tail(rstrip_junk(chosen));
  const std::string text(t.name);
  OptText vid_n = usb_id(vid), pid_n = usb_id(pid);
  if (!vid_n) vid_n = t.vid;
  if (!pid_n) pid_n = t.pid;
  const std::string usb = usb_serial ? std::string(strip_junk(*usb_serial)) : std::string();
  CameraIdentity out;
  out.name = text;
  out.usb_serial = usb.empty() ? std::nullopt : OptText(usb);
  out.vid = vid_n;
  out.pid = pid_n;
  const auto is = [&out](const char *kind, const char *reason) -> CameraIdentity & {
    out.kind = kind;
    out.reason = reason;
    return out;
  };
  if (vid_n && *vid_n != kDepzVid) return is("unknown", "other-vendor");
  if (pid_n && is_isp_pid(*pid_n)) return is("unknown", "recovery-mode");
  const NameReading today = read_name(text);
  if (today.status == "ok" || today.status == "cut") {
    const std::string word = today.family_word.value_or("");
    out.display_name = std::string(kNamePrefix) + " " + word;
    out.family_word = word;
    std::string serial = today.serial_base.value_or("");
    const SerialWord u = split_serial_word(usb);
    if (u.number && ascii_lower(serial) != ascii_lower(u.serial)) serial = u.serial;  // a remembered name
    out.serial = serial;
    if (!usb.empty() && !split_usb_serial_number(usb).second) return is("unrecognised", "not-of-the-scheme");
    const CameraModel *m = camera_model_of_serial(serial);
    if (m == nullptr) return is("current", "invalid-serial");
    out.camera_family = m->camera_family;
    if (pid_n && *pid_n != m->usb_pid) {
      out.expected_pid = m->usb_pid;
      return is("current", "wrong-product-id");
    }
    return is("current", "name");
  }
  const auto words = depz_words(text);
  if (!words) return is("unknown", "not-a-depz-name");
  bool printable = true;
  for (std::string_view w : *words)
    for (uint32_t c : code_points(w))
      if (c < 0x21 || c > 0x7E) printable = false;
  if (!printable || !is_legacy_serial(words->back())) {
    out.serial = shown_serial(usb, text);
    out.display_name = kNamePrefix;
    return is("unrecognised", "not-of-the-scheme");
  }
  const std::vector<std::string_view> all = split_spaces(text);
  const std::string model = join_spaces(all, 0, all.size() - 1);
  out.serial = std::string(words->back());
  out.display_name = all[0] == kNamePrefix ? model : std::string(kNamePrefix) + " " + model;
  out.family_word = std::string(words->front());
  if (const LegacyFamilyWord *w = legacy_family_word(words->front()); w && w->family) out.camera_family = w->family;
  return is("legacy", "legacy");
}

// depz_camera_sdk.cameras.camera_info._record_format
std::optional<int> record_format(std::string_view label, const OptText &usb_serial) {
  const auto [word, crc] = split_usb_serial_number(py_strip(usb_serial.value_or("")));
  if (crc) return split_serial_word(word).format;
  return read_name(label).format;
}

// depz_camera_metadata_codec.io.read_identity's "firmware" without the flash record
std::optional<int> record_firmware(std::string_view label, const OptText &usb_serial) {
  const auto [word, crc] = split_usb_serial_number(py_strip(usb_serial.value_or("")));
  if (crc) return split_serial_word(word).firmware;
  return read_name(label).firmware;
}

std::string_view strip_text(std::string_view s) { return py_strip(s); }
std::string lower_text(std::string_view s) { return ascii_lower(s); }

}  // namespace depz::cameras
