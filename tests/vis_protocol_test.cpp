#include "protocol/vis_protocol.h"

#include <gtest/gtest.h>

#include <cstdint>
#include <vector>

#include "studio/math.h"

namespace hbf::protocol {
namespace {

VisBoneEntry MakeBone(uint8_t idx, float tx, float ty, float tz) {
  VisBoneEntry e{};
  e.bone_index = idx;
  e.matrix[0][0] = 1.0f;
  e.matrix[1][1] = 1.0f;
  e.matrix[2][2] = 1.0f;
  e.matrix[0][3] = tx;
  e.matrix[1][3] = ty;
  e.matrix[2][3] = tz;
  return e;
}

TEST(VisProtocolTest, RoundTripFixedAndVanillaBones) {
  VisPlayerPacket src{};
  src.player_index = 4;
  src.sequence = 55;
  src.gaitsequence = 4;
  src.blending[0] = 128;
  src.blending[1] = 96;
  src.gaitframe = 11.25f;
  src.gaityaw = 45.5f;
  src.gait_movement = 3.75f;
  src.cl_time = 123.45f;
  src.origin[0] = 100.0f;
  src.origin[1] = -200.0f;
  src.origin[2] = 64.0f;

  for (uint8_t i = 0; i < 3; ++i) {
    src.fixed_bones.push_back(MakeBone(i, 100.0f + i, -200.0f, 64.0f + i * 2.0f));
  }

  std::vector<uint8_t> compressed;
  ASSERT_TRUE(PackVisFrame({src}, &compressed));
  EXPECT_LE(compressed.size(), kVisMaxCompressedPayload);

  std::vector<VisPlayerPacket> decoded;
  ASSERT_TRUE(UnpackVisFrame(compressed.data(), compressed.size(), &decoded));
  ASSERT_EQ(decoded.size(), 1u);

  const VisPlayerPacket& dst = decoded[0];
  EXPECT_EQ(dst.player_index, 4);
  EXPECT_EQ(dst.sequence, 55);
  EXPECT_EQ(dst.gaitsequence, 4);
  EXPECT_EQ(dst.blending[0], 128);
  EXPECT_EQ(dst.blending[1], 96);
  EXPECT_FLOAT_EQ(dst.gaitframe, 11.25f);
  EXPECT_FLOAT_EQ(dst.gaityaw, 45.5f);
  EXPECT_FLOAT_EQ(dst.origin[0], 100.0f);
  ASSERT_EQ(dst.fixed_bones.size(), 3u);
  EXPECT_FLOAT_EQ(dst.fixed_bones[2].matrix[0][3], 102.0f);
}

TEST(VisProtocolTest, PreservesArbitrary3DRotationMatrices) {
  const studio::Vec3 test_angles[] = {
      {25.0f, 135.0f, -15.0f},
      {-45.0f, -120.0f, 30.0f},
      {0.0f, 180.0f, 0.0f},
      {85.0f, 0.0f, 90.0f},
  };

  VisPlayerPacket src{};
  src.player_index = 2;
  for (uint8_t idx = 0; idx < 4; ++idx) {
    VisBoneEntry entry{};
    entry.bone_index = idx;
    studio::AngleMatrix(test_angles[idx], entry.matrix);
    entry.matrix[0][3] = 10.0f * (idx + 1);
    entry.matrix[1][3] = -20.0f * (idx + 1);
    entry.matrix[2][3] = 5.5f * (idx + 1);
    src.fixed_bones.push_back(entry);
  }

  std::vector<uint8_t> compressed;
  ASSERT_TRUE(PackVisFrame({src}, &compressed));
  std::vector<VisPlayerPacket> decoded;
  ASSERT_TRUE(UnpackVisFrame(compressed.data(), compressed.size(), &decoded));
  ASSERT_EQ(decoded.size(), 1u);
  ASSERT_EQ(decoded[0].fixed_bones.size(), 4u);

  for (size_t i = 0; i < 4; ++i) {
    for (int r = 0; r < 3; ++r) {
      for (int c = 0; c < 4; ++c) {
        EXPECT_NEAR(decoded[0].fixed_bones[i].matrix[r][c], src.fixed_bones[i].matrix[r][c], 1e-3f)
            << "bone=" << i << " r=" << r << " c=" << c;
      }
    }
  }
}

TEST(VisProtocolTest, RejectsEmptyCorruptAndTruncatedPayloads) {
  std::vector<uint8_t> compressed;
  EXPECT_FALSE(PackVisFrame({}, &compressed));

  std::vector<VisPlayerPacket> out;
  EXPECT_FALSE(UnpackVisFrame(nullptr, 0, &out));

  const uint8_t garbage[8] = {0x10, 0x00, 0xDE, 0xAD, 0xBE, 0xEF, 0x01, 0x02};
  EXPECT_FALSE(UnpackVisFrame(garbage, sizeof(garbage), &out));
}

}  // namespace
}  // namespace hbf::protocol
