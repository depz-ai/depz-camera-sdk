// SPDX-License-Identifier: Apache-2.0
//
// contracts/frame-block/vectors.json: the block in a picture's header, damaged ones, a stream's blocks in a row and
// what a block says of its frame (cameras/frame_block.hpp).
#include "cameras/frame_block.hpp"

#include "parity.hpp"
#include "timing/exposure_model.hpp"

namespace depz::parity {

namespace fb = depz::cameras::frame_block;

namespace {

std::string unhex(const std::string &h) {
  std::string out;
  for (size_t i = 0; i + 1 < h.size(); i += 2) out.push_back(static_cast<char>(std::stoi(h.substr(i, 2), nullptr, 16)));
  return out;
}

std::optional<fb::FrameBlock> parse(const std::string &bytes) {
  return fb::parse_block(reinterpret_cast<const uint8_t *>(bytes.data()), bytes.size());
}

json block_json(const std::optional<fb::FrameBlock> &b) {
  if (!b) return nullptr;
  json eyes = json::array();
  for (const auto &e : b->eyes)
    eyes.push_back(e ? json{e->exposure_lines, e->gain_register, e->frame_length_lines} : json(nullptr));
  return {{"stream", b->stream}, {"number", b->number}, {"stc", b->stc}, {"eyes", eyes},
          {"line_length", b->line_length}, {"multiplier", b->multiplier}};
}

json light_json(const std::optional<timing::OwnExposure> &o) {
  if (!o) return nullptr;
  const auto &r = o->record;
  return {{"exposure_ns", o->exposure_ns},
          {"exposure_uncertainty_ns", o->uncertainty_ns},
          {"gain", o->gain ? json(*o->gain) : json(nullptr)},
          {"record", r ? json{r->frame, r->counter, r->exposure_lines, r->frame_length_lines} : json(nullptr)}};
}

}  // namespace

Result run_frame_block(const std::filesystem::path &contracts) {
  Result r;
  const json v = load(contracts / "frame-block" / "vectors.json");
  const json data = load(contracts / "frame-block" / "frame_block.json");
  for (const auto &[name, f] : data["families"].items()) {
    Check c(r, "family " + name);
    for (const auto &[key, turned] : {std::pair{"from_firmware", false}, std::pair{"from_firmware_turned_eyes", true}}) {
      const json &from = f[key];
      c.truth(std::string(key) + ": unknown firmware", fb::family_of(name, turned, std::nullopt) == nullptr);
      for (int64_t n = 0; n < 100; n++)
        c.truth(std::string(key) + " " + std::to_string(n),
                (fb::family_of(name, turned, n) != nullptr) == (!from.is_null() && n >= from.get<int64_t>()));
    }
  }
  for (const json &p : v["pictures"]) {
    Check c(r, "pictures: " + p["what"].get<std::string>());
    const json got = block_json(fb::of_jpeg(unhex(p["hex"].get<std::string>())));
    c.truth("block " + got.dump(), got == p["block"]);
  }
  for (const json &p : v["blocks"]) {
    Check c(r, "blocks: " + p["what"].get<std::string>());
    const json got = block_json(parse(unhex(p["hex"].get<std::string>())));
    c.truth("block " + got.dump(), got == p["block"]);
  }
  for (const json &s : v["streams"]) {
    Check c(r, "streams: " + s["what"].get<std::string>());
    fb::PictureBlocks blocks;
    std::optional<int64_t> before;
    for (const json &p : s["pictures"]) {
      const int64_t at = p[0].get<int64_t>();
      const auto got = blocks.take(before ? at - *before : 1,
                                   p[1].is_null() ? std::nullopt : parse(unhex(p[1].get<std::string>())));
      before = at;
      c.equal("picture " + std::to_string(at) + " believed", got.believed, p[2].get<bool>());
      c.equal("picture " + std::to_string(at) + " missing", got.missing, p[3].get<int64_t>());
    }
  }
  for (const json &l : v["lights"]) {
    Check c(r, "lights: " + l["what"].get<std::string>());
    const auto block = parse(unhex(l["hex"].get<std::string>()));
    const std::string family = l["family"].get<std::string>();
    const auto model = timing::timing_model(family, "MJPG", l["eye_h"].get<int32_t>(), l["stereo"].get<bool>(),
                                            l["nominal_period_ns"].get<int64_t>());
    const fb::Family *numbers = fb::family_of(family, false, 1000);
    if (!c.truth("block, model, family", block && model && numbers != nullptr)) continue;
    const json got = light_json(fb::exposure_of(*block, *numbers, l["stereo"].get<bool>(), *model, l["frame"].get<int64_t>()));
    c.truth("light " + got.dump(), got == l["light"]);
  }
  return r;
}

}  // namespace depz::parity
