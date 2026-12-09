// SPDX-License-Identifier: Apache-2.0
#include "platform/windows_enum.hpp"

#include <cctype>
#include <cstdio>

#include <nlohmann/json.hpp>

#include "common/abi.hpp"

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
// windows.h first
#include <cfgmgr32.h>
#include <dshow.h>
#include <initguid.h>
// initguid.h before devpkey.h: the property keys are defined here
#include <devpkey.h>
#endif

namespace depz::platform::win {

// ---- parsing ----------------------------------------------------------------------

std::string utf8_of(const std::u16string &s) {
  std::string out;
  out.reserve(s.size());
  for (size_t i = 0; i < s.size(); i++) {
    uint32_t c = s[i];
    if (c >= 0xD800 && c <= 0xDBFF && i + 1 < s.size() && s[i + 1] >= 0xDC00 && s[i + 1] <= 0xDFFF) {
      c = 0x10000 + ((c - 0xD800) << 10) + (static_cast<uint32_t>(s[i + 1]) - 0xDC00);
      i++;
    } else if (c >= 0xD800 && c <= 0xDFFF) {
      c = 0xFFFD;  // unpaired surrogate
    }
    if (c < 0x80) {
      out += static_cast<char>(c);
    } else if (c < 0x800) {
      out += static_cast<char>(0xC0 | (c >> 6));
      out += static_cast<char>(0x80 | (c & 0x3F));
    } else if (c < 0x10000) {
      out += static_cast<char>(0xE0 | (c >> 12));
      out += static_cast<char>(0x80 | ((c >> 6) & 0x3F));
      out += static_cast<char>(0x80 | (c & 0x3F));
    } else {
      out += static_cast<char>(0xF0 | (c >> 18));
      out += static_cast<char>(0x80 | ((c >> 12) & 0x3F));
      out += static_cast<char>(0x80 | ((c >> 6) & 0x3F));
      out += static_cast<char>(0x80 | (c & 0x3F));
    }
  }
  return out;
}

std::u16string utf16_of(const std::string &s) {
  std::u16string out;
  out.reserve(s.size());
  for (size_t i = 0; i < s.size();) {
    const auto b = static_cast<unsigned char>(s[i]);
    uint32_t c = 0xFFFD;
    size_t n = 1;
    if (b < 0x80) {
      c = b;
    } else if ((b >> 5) == 0x6 && i + 1 < s.size()) {
      c = ((b & 0x1Fu) << 6) | (static_cast<unsigned char>(s[i + 1]) & 0x3Fu), n = 2;
    } else if ((b >> 4) == 0xE && i + 2 < s.size()) {
      c = ((b & 0x0Fu) << 12) | ((static_cast<unsigned char>(s[i + 1]) & 0x3Fu) << 6) |
          (static_cast<unsigned char>(s[i + 2]) & 0x3Fu),
      n = 3;
    } else if ((b >> 3) == 0x1E && i + 3 < s.size()) {
      c = ((b & 0x07u) << 18) | ((static_cast<unsigned char>(s[i + 1]) & 0x3Fu) << 12) |
          ((static_cast<unsigned char>(s[i + 2]) & 0x3Fu) << 6) | (static_cast<unsigned char>(s[i + 3]) & 0x3Fu),
      n = 4;
    }
    if (c >= 0x10000) {
      c -= 0x10000;
      out += static_cast<char16_t>(0xD800 + (c >> 10));
      out += static_cast<char16_t>(0xDC00 + (c & 0x3FF));
    } else {
      out += static_cast<char16_t>(c);
    }
    i += n;
  }
  return out;
}

std::vector<std::string> parse_multi_sz(const std::u16string &raw) {
  std::vector<std::string> out;
  size_t start = 0;
  while (start < raw.size()) {
    const size_t end = raw.find(u'\0', start);
    const std::u16string part = raw.substr(start, end == std::u16string::npos ? std::u16string::npos : end - start);
    if (part.empty()) break;
    out.push_back(utf8_of(part));
    if (end == std::u16string::npos) break;
    start = end + 1;
  }
  return out;
}

namespace {

bool is_hex4(const std::string &s, size_t at) {
  if (at + 4 > s.size()) return false;
  for (size_t i = at; i < at + 4; i++)
    if (!std::isxdigit(static_cast<unsigned char>(s[i]))) return false;
  return true;
}

std::string lower(std::string s) {
  for (char &c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  return s;
}

bool starts_with_nocase(const std::string &s, size_t at, const char *prefix) {
  for (size_t i = 0; prefix[i]; i++)
    if (at + i >= s.size() || std::toupper(static_cast<unsigned char>(s[at + i])) != prefix[i]) return false;
  return true;
}

}  // namespace

// USB\VID_([0-9A-F]{4})&PID_([0-9A-F]{4})\([^\]+), whole string, any case (_USB_DEVICE_ID.fullmatch)
std::optional<UsbInstanceId> parse_usb_instance_id(const std::string &id) {
  if (!starts_with_nocase(id, 0, "USB\\VID_") || !is_hex4(id, 8) || !starts_with_nocase(id, 12, "&PID_") ||
      !is_hex4(id, 17) || id.size() < 23 || id[21] != '\\')
    return std::nullopt;
  const std::string tail = id.substr(22);
  if (tail.empty() || tail.find('\\') != std::string::npos) return std::nullopt;
  return UsbInstanceId{lower(id.substr(8, 4)), lower(id.substr(17, 4)), tail};
}

std::optional<std::string> devprop_string(uint32_t prop_type, const std::u16string &raw) {
  if (prop_type != kDevpropTypeString) return std::nullopt;
  const size_t nul = raw.find(u'\0');
  std::string text = utf8_of(raw.substr(0, nul));
  // str.strip(): whitespace at both ends
  const auto ws = [](unsigned char c) { return std::isspace(c) != 0; };
  while (!text.empty() && ws(static_cast<unsigned char>(text.back()))) text.pop_back();
  size_t a = 0;
  while (a < text.size() && ws(static_cast<unsigned char>(text[a]))) a++;
  text.erase(0, a);
  if (text.empty()) return std::nullopt;
  return text;
}

std::optional<UsbDeviceFacts> usb_device_facts(const std::string &instance_id, const std::optional<std::string> &description) {
  const auto m = parse_usb_instance_id(instance_id);
  if (!m || m->vid != "1bcf") return std::nullopt;  // depz_camera_metadata_codec.codec.DEPZ_VID
  UsbDeviceFacts f;
  f.name = description;
  if (m->tail.find('&') == std::string::npos) f.usb_serial = m->tail;
  f.vid = m->vid;
  f.pid = m->pid;
  return f;
}

std::string windows_port(const std::vector<std::string> &location_paths, const std::string &parent_id,
                         const std::string &location) {
  if (!location_paths.empty() && !location_paths[0].empty()) return location_paths[0];
  return (parent_id.empty() ? std::string("?") : parent_id) + "#" + location;
}

std::optional<std::string> instance_id_of_device_path(const std::string &device_path) {
  if (device_path.size() < 4 || device_path[0] != '\\' || device_path[1] != '\\' ||
      (device_path[2] != '?' && device_path[2] != '.') || device_path[3] != '\\')
    return std::nullopt;
  const std::string body = device_path.substr(4);
  const size_t cut = body.find("#{");
  if (cut == std::string::npos || cut == 0) return std::nullopt;
  std::vector<std::string> parts;
  size_t start = 0;
  for (;;) {
    const size_t hash = body.find('#', start);
    if (hash == std::string::npos || hash >= cut) {
      parts.push_back(body.substr(start, cut - start));
      break;
    }
    parts.push_back(body.substr(start, hash - start));
    start = hash + 1;
  }
  if (parts.size() < 3) return std::nullopt;
  std::string out;
  for (const std::string &p : parts) {
    if (p.empty()) return std::nullopt;
    if (!out.empty()) out += '\\';
    out += p;
  }
  for (char &c : out) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
  return out;
}

namespace {
std::string upper(std::string s) {
  for (char &c : s) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
  return s;
}
std::string trimmed(const std::string &s) {
  const size_t a = s.find_first_not_of(" \t\r\n");
  if (a == std::string::npos) return std::string();
  return s.substr(a, s.find_last_not_of(" \t\r\n") - a + 1);
}
}  // namespace

std::optional<InputOnPort> input_on_port(const std::vector<VideoInput> &inputs, const std::string &usb_port,
                                         const std::function<std::optional<std::string>(const std::string &)> &port_of) {
  const std::string want = upper(trimmed(usb_port));
  std::vector<std::string> seen;  // the names so far: the n-th input of a name
  for (size_t position = 0; position < inputs.size(); position++) {
    const VideoInput &v = inputs[position];
    int name_index = 0;
    for (const std::string &n : seen) name_index += n == v.friendly_name ? 1 : 0;
    seen.push_back(v.friendly_name);
    const std::optional<std::string> node = instance_id_of_device_path(v.device_path);
    if (!node) continue;
    const std::optional<std::string> port = port_of(*node);
    if (port && upper(*port) == want)
      return InputOnPort{encode_os_id(static_cast<int>(position), name_index, v.friendly_name), v.friendly_name};
  }
  return std::nullopt;
}

std::string encode_os_id(int enum_index, int name_index, const std::string &friendly_name) {
  return std::to_string(enum_index) + "\x1f" + std::to_string(name_index) + "\x1f" + friendly_name;
}

namespace {
std::optional<int> plain_int(const std::string &s) {  // Python int(): optional sign, digits
  size_t i = (!s.empty() && (s[0] == '-' || s[0] == '+')) ? 1 : 0;
  if (i == s.size() || s.size() - i > 9) return std::nullopt;
  for (size_t k = i; k < s.size(); k++)
    if (!std::isdigit(static_cast<unsigned char>(s[k]))) return std::nullopt;
  return std::stoi(s);
}
}  // namespace

WindowsOsId decode_os_id(const std::string &os_id) {
  const size_t a = os_id.find('\x1f');
  const size_t b = a == std::string::npos ? a : os_id.find('\x1f', a + 1);
  const bool three = b != std::string::npos && os_id.find('\x1f', b + 1) == std::string::npos;
  const auto e = three ? plain_int(os_id.substr(0, a)) : std::nullopt;
  const auto n = three ? plain_int(os_id.substr(a + 1, b - a - 1)) : std::nullopt;
  if (!e || !n)
    throw detail::DepzError(DEPZ_E_INVALID_ARGUMENT,
                            "not a Windows camera os_id: " + os_id +
                                " (expected the value of os_id from the camera list)");
  return {os_id.substr(b + 1), *e, *n};
}

NamedCaptureFacts listing_facts(const std::vector<VideoInput> &inputs, const std::vector<UsbDeviceFacts> &usb) {
  NamedCaptureFacts f;
  for (size_t i = 0; i < inputs.size(); i++) f.captures.push_back({inputs[i].friendly_name, static_cast<int>(i)});
  for (const UsbDeviceFacts &u : usb) f.usb_devices.push_back({u.name, u.usb_serial, u.vid, u.pid, u.usb_port});
  return f;
}

NamedCaptureFacts listing_facts() {
  const std::vector<VideoInput> inputs = video_inputs();
  std::vector<UsbDeviceFacts> usb;
  try {
    usb = depz_usb_devices();
  } catch (const detail::DepzError &) {
    usb.clear();  // the reference fails open: the names alone
  }
  return listing_facts(inputs, usb);
}

VideoInput video_input_of(const std::string &os_id) {
  (void)decode_os_id(os_id);  // invalid_argument before the system's list
  return video_input_at(os_id, video_inputs());
}

VideoInput video_input_at(const std::string &os_id, const std::vector<VideoInput> &inputs) {
  const WindowsOsId id = decode_os_id(os_id);
  if (id.enum_index < 0 || static_cast<size_t>(id.enum_index) >= inputs.size() ||
      inputs[static_cast<size_t>(id.enum_index)].friendly_name != id.friendly_name) {
    nlohmann::json now = nlohmann::json::array();
    for (const VideoInput &v : inputs) now.push_back(v.friendly_name);
    throw detail::DepzError(DEPZ_E_CAMERA_NOT_FOUND,
                            "no DirectShow camera '" + id.friendly_name + "' at index " + std::to_string(id.enum_index),
                            nlohmann::json{{"name", id.friendly_name}, {"index", id.enum_index}, {"now", now}}.dump());
  }
  return inputs[static_cast<size_t>(id.enum_index)];
}

// ---- the system's lists ----------------------------------------------------------

#if defined(_WIN32)

namespace {

// COM for this thread for the length of a call (an apartment the caller made
// already is used as it is).
struct ComScope {
  bool mine = false;
  ComScope() {
    const HRESULT hr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    mine = SUCCEEDED(hr);  // S_OK or S_FALSE: ours to give back; RPC_E_CHANGED_MODE: the caller's
  }
  ~ComScope() {
    if (mine) CoUninitialize();
  }
  ComScope(const ComScope &) = delete;
  ComScope &operator=(const ComScope &) = delete;
};

template <class T>
struct Com {
  T *p = nullptr;
  ~Com() {
    if (p) p->Release();
  }
  Com() = default;
  Com(const Com &) = delete;
  Com &operator=(const Com &) = delete;
  T **put() { return &p; }
  T *operator->() const { return p; }
};

std::u16string u16(const wchar_t *w, size_t n) {
  return std::u16string(reinterpret_cast<const char16_t *>(w), n);
}

std::string bag_string(IPropertyBag *bag, const wchar_t *name) {
  VARIANT v;
  VariantInit(&v);
  std::string out;
  if (SUCCEEDED(bag->Read(name, &v, nullptr)) && v.vt == VT_BSTR && v.bstrVal != nullptr)
    out = utf8_of(u16(v.bstrVal, SysStringLen(v.bstrVal)));
  VariantClear(&v);
  return out;
}

[[noreturn]] void io_error(const std::string &what, long code) {
  char hex[16];
  std::snprintf(hex, sizeof hex, "%#lx", static_cast<unsigned long>(code));
  throw detail::DepzError(DEPZ_E_IO_ERROR, what + ": " + hex);
}

}  // namespace

std::vector<VideoInput> video_inputs() {
  ComScope com;
  Com<ICreateDevEnum> devenum;
  HRESULT hr = CoCreateInstance(CLSID_SystemDeviceEnum, nullptr, CLSCTX_INPROC_SERVER, IID_ICreateDevEnum,
                                reinterpret_cast<void **>(devenum.put()));
  if (FAILED(hr)) io_error("the DirectShow device enumerator cannot be created", hr);
  Com<IEnumMoniker> monikers;
  hr = devenum->CreateClassEnumerator(CLSID_VideoInputDeviceCategory, monikers.put(), 0);
  std::vector<VideoInput> out;
  if (hr == S_FALSE || monikers.p == nullptr) return out;  // the category is empty
  if (FAILED(hr)) io_error("the DirectShow video inputs cannot be listed", hr);
  for (;;) {
    Com<IMoniker> m;
    if (monikers->Next(1, m.put(), nullptr) != S_OK) break;
    Com<IPropertyBag> bag;
    if (FAILED(m->BindToStorage(nullptr, nullptr, IID_IPropertyBag, reinterpret_cast<void **>(bag.put())))) continue;
    out.push_back({bag_string(bag.p, L"FriendlyName"), bag_string(bag.p, L"DevicePath")});
  }
  return out;
}

namespace {

std::u16string device_ids_usb() {
  const ULONG flags = CM_GETIDLIST_FILTER_ENUMERATOR | CM_GETIDLIST_FILTER_PRESENT;
  for (int attempt = 0; attempt < 3; attempt++) {  // the list may grow between the calls
    ULONG n = 0;
    CONFIGRET cr = CM_Get_Device_ID_List_SizeW(&n, L"USB", flags);
    if (cr != CR_SUCCESS) io_error("CM_Get_Device_ID_List_SizeW: CONFIGRET", static_cast<long>(cr));
    std::wstring buf(n + 1, L'\0');
    cr = CM_Get_Device_ID_ListW(L"USB", buf.data(), n + 1, flags);
    if (cr == CR_BUFFER_SMALL) continue;
    if (cr != CR_SUCCESS) io_error("CM_Get_Device_ID_ListW: CONFIGRET", static_cast<long>(cr));
    return u16(buf.data(), buf.size());
  }
  throw detail::DepzError(DEPZ_E_IO_ERROR, "CM_Get_Device_ID_ListW: the device list kept changing");
}

// The bus-reported description of a device; none when it cannot be read.
std::optional<std::string> bus_reported_description(const std::string &device_id) {
  const std::u16string id16 = utf16_of(device_id);
  const std::wstring wid(id16.begin(), id16.end());
  DEVINST inst = 0;
  if (CM_Locate_DevNodeW(&inst, const_cast<wchar_t *>(wid.c_str()), CM_LOCATE_DEVNODE_NORMAL) != CR_SUCCESS)
    return std::nullopt;
  DEVPROPTYPE type = 0;
  ULONG size = 0;
  if (CM_Get_DevNode_PropertyW(inst, &DEVPKEY_Device_BusReportedDeviceDesc, &type, nullptr, &size, 0) !=
      CR_BUFFER_SMALL)
    return std::nullopt;
  std::wstring buf((size + 1) / 2, L'\0');
  if (CM_Get_DevNode_PropertyW(inst, &DEVPKEY_Device_BusReportedDeviceDesc, &type,
                               reinterpret_cast<PBYTE>(buf.data()), &size, 0) != CR_SUCCESS)
    return std::nullopt;
  if (size % 2) return std::nullopt;
  return devprop_string(type, u16(buf.data(), size / 2));
}

// A device property's raw UTF-16 value (a string or a string list); none when it cannot be read.
std::optional<std::u16string> devnode_property(DEVINST inst, const DEVPROPKEY &key) {
  DEVPROPTYPE type = 0;
  ULONG size = 0;
  if (CM_Get_DevNode_PropertyW(inst, &key, &type, nullptr, &size, 0) != CR_BUFFER_SMALL) return std::nullopt;
  std::wstring buf((size + 1) / 2 + 1, L'\0');
  if (CM_Get_DevNode_PropertyW(inst, &key, &type, reinterpret_cast<PBYTE>(buf.data()), &size, 0) != CR_SUCCESS)
    return std::nullopt;
  if (type != DEVPROP_TYPE_STRING && type != DEVPROP_TYPE_STRING_LIST) return std::nullopt;
  return u16(buf.data(), size / 2);
}

// The USB device's port (windows_port: the reference's depz_camera_metadata_codec._camlock.windows_port); none
// when its node cannot be found.
std::optional<std::string> usb_port_of(const std::string &device_id) {
  const std::u16string id16 = utf16_of(device_id);
  const std::wstring wid(id16.begin(), id16.end());
  DEVINST inst = 0;
  if (CM_Locate_DevNodeW(&inst, const_cast<wchar_t *>(wid.c_str()), CM_LOCATE_DEVNODE_NORMAL) != CR_SUCCESS)
    return std::nullopt;
  std::vector<std::string> paths;
  if (auto raw = devnode_property(inst, DEVPKEY_Device_LocationPaths)) paths = parse_multi_sz(*raw);
  std::string parent_id, location;
  DEVINST parent = 0;
  if (CM_Get_Parent(&parent, inst, 0) == CR_SUCCESS) {
    wchar_t pid[MAX_DEVICE_ID_LEN + 1] = {0};
    if (CM_Get_Device_IDW(parent, pid, MAX_DEVICE_ID_LEN, 0) == CR_SUCCESS)
      parent_id = utf8_of(u16(pid, wcslen(pid)));
  }
  if (auto raw = devnode_property(inst, DEVPKEY_Device_LocationInfo)) {
    const size_t nul = raw->find(u'\0');
    location = utf8_of(raw->substr(0, nul));
  }
  return windows_port(paths, parent_id, location);
}

}  // namespace

std::optional<std::string> usb_port_of_node(const std::string &instance_id) {
  const std::u16string id16 = utf16_of(instance_id);
  const std::wstring wid(id16.begin(), id16.end());
  DEVINST inst = 0;
  if (CM_Locate_DevNodeW(&inst, const_cast<wchar_t *>(wid.c_str()), CM_LOCATE_DEVNODE_NORMAL) != CR_SUCCESS)
    return std::nullopt;
  for (int level = 0; level < 4; level++) {
    wchar_t id[MAX_DEVICE_ID_LEN + 1] = {0};
    if (CM_Get_Device_IDW(inst, id, MAX_DEVICE_ID_LEN, 0) != CR_SUCCESS) return std::nullopt;
    const std::string node = utf8_of(u16(id, wcslen(id)));
    if (parse_usb_instance_id(node)) return usb_port_of(node);
    DEVINST parent = 0;
    if (CM_Get_Parent(&parent, inst, 0) != CR_SUCCESS) return std::nullopt;
    inst = parent;
  }
  return std::nullopt;
}

std::vector<UsbDeviceFacts> depz_usb_devices() {
  std::vector<UsbDeviceFacts> out;
  for (const std::string &id : parse_multi_sz(device_ids_usb())) {
    if (!usb_device_facts(id, std::nullopt)) continue;
    if (auto f = usb_device_facts(id, bus_reported_description(id))) {
      f->usb_port = usb_port_of(id);
      out.push_back(std::move(*f));
    }
  }
  return out;
}

#else

std::vector<VideoInput> video_inputs() { return {}; }
std::vector<UsbDeviceFacts> depz_usb_devices() { return {}; }
std::optional<std::string> usb_port_of_node(const std::string &) { return std::nullopt; }

#endif

}  // namespace depz::platform::win
