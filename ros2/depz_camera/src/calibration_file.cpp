// Copyright 2026 DEPZ
//
// Licensed under the Apache License, Version 2.0 (the "License");
// you may not use this file except in compliance with the License.
// You may obtain a copy of the License at
//
//     http://www.apache.org/licenses/LICENSE-2.0
//
// Unless required by applicable law or agreed to in writing, software
// distributed under the License is distributed on an "AS IS" BASIS,
// WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
// See the License for the specific language governing permissions and
// limitations under the License.

#include "calibration_file.hpp"

#include <cctype>
#include <fstream>
#include <sstream>
#include <stdexcept>
#include <utility>
#include <vector>

namespace depz_ros2
{

namespace
{

// Just enough of JSON to find a few strings by their path ("depz.serial"): the SDK has read the
// text as a calibration already, so it is well formed.
class Scan
{
public:
  explicit Scan(const std::string & text)
  : t_(text) {}

  // Every string value of the document with its path, objects only (arrays are skipped).
  std::vector<std::pair<std::string, std::string>> strings()
  {
    std::vector<std::pair<std::string, std::string>> out;
    value("", out);
    space();
    if (i_ != t_.size()) {bad();}
    return out;
  }

private:
  void bad() const {throw std::runtime_error("not JSON");}
  void space()
  {
    while (i_ < t_.size() && std::isspace(static_cast<unsigned char>(t_[i_]))) {i_++;}
  }
  char peek()
  {
    space();
    if (i_ >= t_.size()) {bad();}
    return t_[i_];
  }
  void expect(char c)
  {
    if (peek() != c) {bad();}
    i_++;
  }
  std::string text()
  {
    expect('"');
    std::string s;
    while (i_ < t_.size() && t_[i_] != '"') {
      if (t_[i_] == '\\') {
        if (++i_ >= t_.size()) {bad();}
        if (t_[i_] == 'u') {  // not in a serial: kept as written
          s += "\\u";
          i_++;
          continue;
        }
        const char c = t_[i_];
        s += c == 'n' ? '\n' : c == 't' ? '\t' : c == 'r' ? '\r' : c == 'b' ? '\b' : c == 'f' ?
          '\f' : c;
      } else {
        s += t_[i_];
      }
      i_++;
    }
    expect('"');
    return s;
  }
  void value(const std::string & path, std::vector<std::pair<std::string, std::string>> & out)
  {
    const char c = peek();
    if (c == '{') {
      i_++;
      if (peek() == '}') {
        i_++;
        return;
      }
      for (;; ) {
        const std::string key = text();
        expect(':');
        value(path.empty() ? key : path + "." + key, out);
        if (peek() == ',') {
          i_++;
          continue;
        }
        expect('}');
        return;
      }
    }
    if (c == '[') {
      i_++;
      if (peek() == ']') {
        i_++;
        return;
      }
      for (;; ) {
        value(path + "[]", out);
        if (peek() == ',') {
          i_++;
          continue;
        }
        expect(']');
        return;
      }
    }
    if (c == '"') {
      out.emplace_back(path, text());
      return;
    }
    // a number, true, false or null
    const size_t from = i_;
    while (i_ < t_.size() && t_[i_] != ',' && t_[i_] != '}' && t_[i_] != ']' &&
      !std::isspace(static_cast<unsigned char>(t_[i_])))
    {
      i_++;
    }
    if (i_ == from) {bad();}
  }

  const std::string & t_;
  size_t i_ = 0;
};

}  // namespace

std::string serial_in(const std::string & json)
{
  std::string serial, where;
  for (const auto & [path, value] : Scan(json).strings()) {
    if (path != "serial_number" && path != "depz.serial" &&
      path != "depz_calibration_report.serial")
    {
      continue;
    }
    if (value.empty()) {continue;}
    if (!serial.empty() && !same_serial(serial, value)) {
      throw std::runtime_error(
              "it names two cameras: " + where + " " + serial + ", " + path + " " + value);
    }
    serial = value, where = path;
  }
  return serial;
}

bool same_serial(const std::string & a, const std::string & b)
{
  if (a.size() != b.size()) {return false;}
  for (size_t i = 0; i < a.size(); i++) {
    if (std::toupper(static_cast<unsigned char>(a[i])) !=
      std::toupper(static_cast<unsigned char>(b[i])))
    {
      return false;
    }
  }
  return true;
}

CalibrationFile read_calibration_file(const std::string & path)
{
  std::ifstream in(path, std::ios::binary);
  if (!in) {throw std::runtime_error("calibration: " + path + " cannot be read");}
  std::ostringstream text;
  text << in.rdbuf();
  try {
    depz::Calibration calibration = depz::Calibration::from_json(text.str());
    if (!calibration.is_stereo()) {
      throw std::runtime_error(
              "calibration: " + path + " is a mono calibration, not a stereo pair's");
    }
    CalibrationFile file{path, std::move(calibration), serial_in(text.str()), ""};
    file.lens_model = file.calibration.info().lens_model;
    return file;
  } catch (const depz::DepzError & e) {
    throw std::runtime_error(
            "calibration: " + path + " is not an SDK calibration JSON (" + e.what() + ")");
  } catch (const std::runtime_error & e) {
    const std::string what = e.what();
    if (what.rfind("calibration: ", 0) == 0) {throw;}
    throw std::runtime_error("calibration: " + path + ": " + what);
  }
}

}  // namespace depz_ros2
