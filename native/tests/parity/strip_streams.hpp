// SPDX-License-Identifier: Apache-2.0
//
// contracts/first-frames/strip_vectors.json, `streams` and `openings`: what the pictures of a start give, and what a
// camera opened for its calibration gives, on a clock of its own. Run by the open harness (start_pictures.cpp: a
// record verifies when the vectors say so) and by the closed one (parity_closed.cpp: the codec's own verification).
#pragma once

#include <algorithm>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "common/abi.hpp"
#include "parity.hpp"
#include "platform/capture_stream.hpp"
#include "sources/strip_reader.hpp"

namespace depz::parity::strips {

inline std::string bytes64(const json &j) {
  const std::vector<uint8_t> b = base64(j.get<std::string>());
  return std::string(b.begin(), b.end());
}

inline int32_t crc16(const std::string &data) {
  uint32_t crc = 0xFFFF;
  for (const char c : data) {
    crc ^= static_cast<uint32_t>(static_cast<unsigned char>(c)) << 8;
    for (int bit = 0; bit < 8; bit++) crc = (crc & 0x8000 ? crc << 1 ^ 0x1021U : crc << 1) & 0xFFFF;
  }
  return static_cast<int32_t>(crc);
}

inline sources::StripPiece piece_of(const std::string &message, int32_t number, int32_t size) {
  sources::StripPiece p;
  p.tag = crc16(message.substr(0, 40)) & 0xFF;
  p.length = static_cast<int32_t>(message.size());
  p.number = number;
  p.data = message.substr(static_cast<size_t>(number) * static_cast<size_t>(size), static_cast<size_t>(size));
  p.data.resize(static_cast<size_t>(size));
  return p;
}

// The camera of an opening, 1280x360: every stream it gives, and the clock they run on.
struct Camera {
  static constexpr int32_t kWidth = 1280, kHeight = 360, kLines = 24, kData = 230;
  const json &starts;
  std::string message;
  int64_t now = 0;
  size_t started = 0;
  int open = 0;

  // A picture in NV12, the strip's lines and the 8 below: cells of 4 x 4.
  std::string picture(const std::string &word) const {
    std::string luma(static_cast<size_t>(kWidth) * (kLines + 16), '\x5a');
    if (word == "clean") return luma;
    const sources::StripPiece p = piece_of(message, word == "strip" ? 0 : std::stoi(word), kData);
    std::string data{'\xd5', '\x2c', '\x02', static_cast<char>(p.tag),
                     static_cast<char>(p.length >> 8), static_cast<char>(p.length & 0xFF),
                     static_cast<char>(p.number >> 8), static_cast<char>(p.number & 0xFF)};
    data += p.data;
    const int32_t sum = crc16(data) ^ (word == "strip" ? 1 : 0);
    data += static_cast<char>(sum >> 8);
    data += static_cast<char>(sum & 0xFF);
    for (size_t k = 0; k < 8 * data.size(); k++)
      for (size_t y = 0; y < 4; y++)
        for (size_t x = 0; x < 4; x++)
          luma[(k / 320 * 4 + y) * kWidth + k % 320 * 4 + x] =
              static_cast<unsigned char>(data[k / 8]) >> (7 - k % 8) & 1 ? '\xeb' : '\x10';
    return luma;
  }

  struct Stream final : platform::CaptureStream {
    Camera &c;
    std::vector<std::pair<int64_t, std::string>> coming;
    size_t at = 0;
    bool closed = false;
    Stream(Camera &camera, const json &start) : c(camera) {
      const int64_t first = start.at("first_ms"), fps = start.at("fps");
      std::istringstream words(start.at("pictures").get<std::string>());
      std::string word;
      for (int64_t k = 0; words >> word; k++) coming.emplace_back(c.now + first + 1000 * k / fps, word);
      c.open++;
    }
    ~Stream() override { close(); }
    std::optional<platform::StreamFrame> next(int32_t timeout_ms) override {
      if (at == coming.size() || coming[at].first > c.now + timeout_ms) {
        c.now += timeout_ms;
        return std::nullopt;
      }
      c.now = std::max(c.now, coming[at].first);
      const std::string &word = coming[at++].second;
      if (word == "stopped") throw detail::DepzError(DEPZ_E_CAPTURE_STOPPED, "stopped");
      platform::StreamFrame f;
      if (word != "unreadable") f.payload = c.picture(word);
      return f;
    }
    void close() override {
      if (!closed) c.open--;
      closed = true;
    }
    int32_t width() const noexcept override { return kWidth; }
    int32_t height() const noexcept override { return kHeight; }
    std::string fourcc() const override { return "NV12"; }
    const char *clock_domain() const noexcept override { return "linux_monotonic"; }
  };

  std::unique_ptr<platform::CaptureStream> start() {
    const json &s = starts.at(started++);
    if (s.contains("refused")) {
      const std::string code = s.at("refused");
      if (code != depz_status_name(DEPZ_E_CAMERA_BUSY)) throw std::runtime_error("a refusal this runner does not know: " + code);
      throw detail::DepzError(DEPZ_E_CAMERA_BUSY, "refused");
    }
    return std::make_unique<Stream>(*this, s);
  }
};

// verifier(usb serial number or null, the record the vectors say is whole, "" for none): a stream's Verify.
using Verifier = std::function<sources::StripReader::Verify(const json &usb_serial, const std::string &whole)>;

inline void run(Result &r, const json &doc, const Verifier &verifier) {
  using sources::StripReader;
  using Seen = StripReader::Seen;
  const json &messages = doc.at("messages");
  for (const json &cs : doc.at("streams")) {
    Check c(r, "strips, a stream: " + cs.at("what").get<std::string>());
    const std::string whole = cs.at("record").is_null() ? "" : bytes64(messages.at(cs.at("record").get<std::string>()));
    StripReader reader(cs.at("width"), cs.at("height"), verifier(cs.at("usb_serial"), whole));
    int64_t decided = -1, i = 0;
    for (const json &w : cs.at("pictures")) {
      const std::string word = w;
      const size_t space = word.rfind(' ');
      if (space != std::string::npos) {
        const sources::StripPiece p =
            piece_of(bytes64(messages.at(word.substr(0, space))), std::stoi(word.substr(space + 1)), cs.at("data_bytes"));
        reader.note(Seen::kStrip, &p);
      } else {
        reader.note(word == "strip"      ? Seen::kStrip
                    : word == "doubtful" ? Seen::kDoubtful
                    : word == "clean"    ? Seen::kClean
                                         : Seen::kUnreadable);
      }
      if (reader.result() != sources::StripResult::kReading) {
        decided = i;
        break;
      }
      i++;
    }
    reader.stop();
    c.equal("decided_at", decided, cs.at("decided_at").is_null() ? -1 : cs.at("decided_at").get<int64_t>());
    c.truth(std::string("result ") + sources::strip_result_name(reader.result()),
            sources::strip_result_name(reader.result()) == cs.at("result").get<std::string>());
    c.truth("record", reader.record() == whole);
    const sources::StripResult said = reader.result();
    c.truth("it stays", reader.note(Seen::kClean) == said && reader.note(Seen::kStrip) == said);
  }
  for (const json &cs : doc.at("openings")) {
    Check c(r, "strips, an opening: " + cs.at("what").get<std::string>());
    Camera camera{cs.at("starts"), bytes64(messages.at(cs.at("message").get<std::string>()))};
    std::string result, error;
    try {
      const StripReader reader = sources::read_strips([&](int64_t) { return camera.start(); },
                                                      verifier(cs.at("usb_serial"), camera.message), [&] { return camera.now; });
      result = sources::strip_result_name(reader.result());
      c.truth("record", reader.record() == (result == "whole" ? camera.message : ""));
    } catch (const detail::DepzError &e) {
      error = depz_status_name(e.code());
    }
    c.truth("result " + result, result == (cs.at("result").is_null() ? "" : cs.at("result").get<std::string>()));
    c.truth("error " + error, error == (cs.at("error").is_null() ? "" : cs.at("error").get<std::string>()));
    c.equal("started", static_cast<int64_t>(camera.started), cs.at("started").get<int64_t>());
    c.equal("ended_ms", camera.now, cs.at("ended_ms").get<int64_t>());
    c.equal("streams left open", camera.open, 0);
  }
}

}  // namespace depz::parity::strips
