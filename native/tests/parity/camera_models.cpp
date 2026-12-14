// SPDX-License-Identifier: Apache-2.0
//
// The camera-models family (contracts/camera_models.json, usb_pids.json): the
// catalog's camera models, their lookups by serial, product id and sku, and the
// serial rule (cameras/camera_models.hpp; Python: depz_camera_metadata_codec.codec).
#include <string>

#include "cameras/camera_models.hpp"
#include "parity.hpp"

namespace depz::parity {

namespace {

// A camera model as the reference's CameraModel record.
json model_json(const cameras::CameraModel &m) {
  return {{"id", m.id},
          {"sku", m.sku},
          {"former_skus", m.former_skus},
          {"serial_prefix", m.serial_prefix},
          {"camera_family", m.camera_family},
          {"firmware_image", m.firmware_image},
          {"usb_pid", m.usb_pid},
          {"eye_rotations_deg", m.eye_rotations_deg},
          {"eyes_swapped", m.eyes_swapped},
          {"mono", m.mono},
          {"lens_class", m.lens_class},
          {"baseline_m", m.baseline_m ? json(*m.baseline_m) : json(nullptr)},
          {"name", m.name},
          {"short_name", m.short_name}};
}

std::string upper(std::string s) {
  for (char &c : s)
    if (c >= 'a' && c <= 'z') c = static_cast<char>(c - 'a' + 'A');
  return s;
}

}  // namespace

Result run_camera_models(const std::filesystem::path &contracts) {
  Result r;
  const json models = load(contracts / "camera_models.json");
  {
    Check c(r, "camera_models catalog_commit");
    c.equal("catalog_commit", std::string(cameras::catalog_commit()), models.at("catalog_commit").get<std::string>());
  }
  {
    Check c(r, "camera_models count");
    c.equal("count", cameras::camera_models().size(), models.at("camera_models").size());
  }
  for (const json &m : models.at("camera_models")) {
    Check c(r, "camera_models " + m.at("id").get<std::string>());
    const std::string prefix = m.at("serial_prefix").get<std::string>();
    const std::string pid = m.at("usb_pid").get<std::string>();
    const std::string serial = prefix + "AB12CD34";
    const cameras::CameraModel *found[] = {
        cameras::camera_model_of_serial(serial), cameras::camera_model_of_pid(pid),
        cameras::camera_model_of_pid(upper(pid)), cameras::camera_model_of_pid(int64_t{std::stoll(pid, nullptr, 16)}),
        cameras::camera_model_of_sku(m.at("sku").get<std::string>())};
    bool all = true;
    for (const cameras::CameraModel *x : found) all = c.truth("a lookup found nothing", x != nullptr) && all;
    if (!all) continue;
    for (const cameras::CameraModel *x : found)
      c.truth("record " + model_json(*x).dump() + " != " + m.dump(), model_json(*x) == m);
    for (const json &f : m.at("former_skus")) {
      const cameras::CameraModel *x = cameras::camera_model_of_sku(f.get<std::string>());
      c.truth("former sku " + f.get<std::string>(), x != nullptr && x->id == m.at("id").get<std::string>());
    }
    // the serial rule: the prefix + exactly 8 of A-Z 0-9
    for (const std::string &bad : {prefix + "AB12CD3", prefix + "AB12CD345", prefix + "ab12cd34", prefix + "AB12CD3-"})
      c.truth("valid: " + bad, !cameras::is_valid_serial(bad));
    c.truth("not valid: " + serial, cameras::is_valid_serial(serial));
    const auto rot = found[0]->eye_rotations_deg;
    const auto sensor = [](int32_t x) { return x == 0 || x == 90 || x == -90; };
    c.truth("eye_rotations_deg (" + std::to_string(rot[0]) + ", " + std::to_string(rot[1]) + ")",
            sensor(rot[0]) && sensor(rot[1]) && (rot[0] != 0) == (rot[1] != 0));
  }
  const json pids = load(contracts / "usb_pids.json");
  for (const json &p : pids.at("usb_pids")) {
    Check c(r, "usb_pids " + p.at("usb_pid").get<std::string>());
    const cameras::CameraModel *m = cameras::camera_model_of_pid(p.at("usb_pid").get<std::string>());
    c.truth("no model", m != nullptr) && c.equal("variant_id", m->id, p.at("variant_id").get<std::string>());
  }
  return r;
}

}  // namespace depz::parity
