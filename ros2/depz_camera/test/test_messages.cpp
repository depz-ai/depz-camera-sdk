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

// picture_texture() and blind_cloud() (messages.hpp), the pieces of the node's answer to a covered
// lens, against numbers worked out by hand.
//
// mono8() (messages.hpp) gives the bytes its comment promises, Y = (3735 B + 19235 G + 9798 R +
// 2^14) >> 15, whatever the width: the loop under it is vectorized, and a vector loop gets its last
// pixels from another piece of code than its first ones. Widths shorter than a vector, odd, and
// long; rows with padding after them; the extremes of every channel.
#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <random>
#include <vector>

#include "messages.hpp"

namespace
{

// The formula, one pixel, in 64 bits and with the division spelled out: not the code under test.
uint8_t luma(uint8_t blue, uint8_t green, uint8_t red)
{
  const uint64_t sum = 3735ull * blue + 19235ull * green + 9798ull * red + 16384ull;
  return static_cast<uint8_t>(sum / 32768ull);
}

// BGR8 pixels, `padding` bytes after each row; image() is what the SDK hands over.
struct Bgr
{
  int32_t width, height, padding;
  std::vector<uint8_t> bytes;

  Bgr(int32_t columns, int32_t rows, int32_t row_padding, std::vector<uint8_t> pixels)
  : width(columns), height(rows), padding(row_padding),
    bytes(static_cast<size_t>((3 * columns + row_padding) * rows))
  {
    for (int32_t y = 0; y < rows; y++) {
      std::copy_n(
        &pixels[static_cast<size_t>(3 * columns) * y], 3 * columns,
        &bytes[static_cast<size_t>(3 * columns + row_padding) * y]);
    }
  }

  depz_image_t image() const
  {
    depz_image_t img{};
    img.struct_size = sizeof img;
    img.data = bytes.data();
    img.width = width;
    img.height = height;
    img.stride_bytes = 3 * width + padding;
    img.format = DEPZ_PIX_BGR8;
    return img;
  }
};

void expect_luma_of(const Bgr & in, const std::vector<uint8_t> & pixels)
{
  depz_ros2::Header header;
  header.frame_id = "optical";
  header.stamp.sec = 7;
  const sensor_msgs::msg::Image out = depz_ros2::mono8(in.image(), header);

  ASSERT_EQ(out.encoding, "mono8");
  ASSERT_EQ(out.width, static_cast<uint32_t>(in.width));
  ASSERT_EQ(out.height, static_cast<uint32_t>(in.height));
  ASSERT_EQ(out.step, static_cast<uint32_t>(in.width));
  ASSERT_EQ(out.data.size(), static_cast<size_t>(in.width) * in.height);
  EXPECT_EQ(out.header.frame_id, "optical");
  EXPECT_EQ(out.header.stamp.sec, 7);
  for (size_t i = 0; i < out.data.size(); i++) {
    ASSERT_EQ(out.data[i], luma(pixels[3 * i], pixels[3 * i + 1], pixels[3 * i + 2]))
      << "pixel " << i << " of " << in.width << "x" << in.height << " (padding " << in.padding <<
      ")";
  }
}

TEST(Mono8, RandomImagesOfEveryWidthClass) {
  std::mt19937 random(2026);
  for (const int32_t width : {1, 2, 3, 5, 15, 16, 17, 31, 32, 33, 63, 64, 65, 100, 641, 1279}) {
    for (const int32_t padding : {0, 5}) {
      for (const int32_t height : {1, 3}) {
        std::vector<uint8_t> pixels(static_cast<size_t>(3 * width * height));
        for (uint8_t & byte : pixels) {
          byte = static_cast<uint8_t>(random());
        }
        expect_luma_of(Bgr(width, height, padding, pixels), pixels);
      }
    }
  }
}

TEST(Mono8, EveryValueOfEveryChannelBesideTheExtremesOfTheOthers) {
  std::vector<uint8_t> pixels;
  for (int channel = 0; channel < 3; channel++) {
    for (const int other : {0, 255}) {
      for (const int other_too : {0, 255}) {
        for (int value = 0; value < 256; value++) {
          uint8_t bgr[3];
          bgr[channel] = static_cast<uint8_t>(value);
          bgr[(channel + 1) % 3] = static_cast<uint8_t>(other);
          bgr[(channel + 2) % 3] = static_cast<uint8_t>(other_too);
          pixels.insert(pixels.end(), bgr, bgr + 3);
        }
      }
    }
  }
  const int32_t width = static_cast<int32_t>(pixels.size() / 3);
  expect_luma_of(Bgr(width, 1, 0, pixels), pixels);
}

TEST(Mono8, BlackStaysBlackAndWhiteStaysWhite) {
  const std::vector<uint8_t> black(3 * 37 * 2, 0), white(3 * 37 * 2, 255);
  expect_luma_of(Bgr(37, 2, 0, black), black);
  expect_luma_of(Bgr(37, 2, 0, white), white);
  EXPECT_EQ(luma(255, 255, 255), 255);
}

// Columns of grey: 0 100 0 100 ... every 4th pixel of a row is 0 (x = 0, 4, 8, ...): all equal, no
// texture; every 2nd column 0 and 255 on the 4-pixel step still has none; a step of 4 between 0
// and 200 (a stripe 4 pixels wide) is 200 at every sample.
TEST(PictureTexture, FlatIsZeroAndStripesAreTheirContrast) {
  const int32_t width = 64, height = 16;
  std::vector<uint8_t> flat(static_cast<size_t>(3 * width * height), 90);
  EXPECT_EQ(depz_ros2::picture_texture(Bgr(width, height, 0, flat).image()), 0.0);

  std::vector<uint8_t> stripes(flat.size());
  for (int32_t y = 0; y < height; y++) {
    for (int32_t x = 0; x < width; x++) {
      const uint8_t value = (x / 4) % 2 ? 200 : 0;
      for (int c = 0; c < 3; c++) {
        stripes[static_cast<size_t>(3 * (y * width + x) + c)] = value;
      }
    }
  }
  EXPECT_EQ(depz_ros2::picture_texture(Bgr(width, height, 0, stripes).image()), 200.0);
}

// The pinhole of 8 x 4 pixels, fx = fy = 4, centre (4, 2): the cloud is the wall z = 0.5 as the
// pinhole sees it.
TEST(BlindCloud, IsTheWallTheLensWouldSee) {
  depz_frame_info_t pinhole{};
  pinhole.intrinsics_fx = pinhole.intrinsics_fy = 4.0;
  pinhole.intrinsics_cx = 4.0, pinhole.intrinsics_cy = 2.0;
  depz_ros2::Header header;
  header.frame_id = "optical";
  const sensor_msgs::msg::PointCloud2 cloud = depz_ros2::blind_cloud(pinhole, 8, 4, 2, 0.5, header);
  ASSERT_EQ(cloud.width, 4u);
  ASSERT_EQ(cloud.height, 2u);
  ASSERT_EQ(cloud.point_step, 12u);
  EXPECT_TRUE(cloud.is_dense);
  EXPECT_EQ(cloud.header.frame_id, "optical");
  const float * xyz = reinterpret_cast<const float *>(cloud.data.data());
  for (size_t v = 0; v < 2; v++) {
    for (size_t u = 0; u < 4; u++) {
      const float * p = xyz + 3 * (v * 4 + u);
      EXPECT_FLOAT_EQ(p[0], static_cast<float>((2.0 * static_cast<double>(u) - 4.0) / 4.0 * 0.5));
      EXPECT_FLOAT_EQ(p[1], static_cast<float>((2.0 * static_cast<double>(v) - 2.0) / 4.0 * 0.5));
      EXPECT_FLOAT_EQ(p[2], 0.5f);
    }
  }
}

}  // namespace
