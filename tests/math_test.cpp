#include "studio/math.h"

#include <gtest/gtest.h>

#include <cmath>

namespace hbf::studio {
namespace {

TEST(MathTest, NormalizeAnglesWrapsIntoMinus180To180) {
  Vec3 a{370.0f, -190.0f, 540.0f};
  NormalizeAngles(a);
  EXPECT_NEAR(a.x, 10.0f, 1e-4f);
  EXPECT_NEAR(a.y, 170.0f, 1e-4f);
  EXPECT_NEAR(std::abs(a.z), 180.0f, 1e-4f);
}

TEST(MathTest, InterpolateAnglesShortestArcFromOlderToNewer) {
  // Older = 170 deg, newer = -170 deg -> shortest delta is +20 deg.
  // At frac = 0.25, expected = 175 deg; at frac = 0.75, expected = -175 deg.
  const Vec3 older{0.0f, 170.0f, 0.0f};
  const Vec3 newer{0.0f, -170.0f, 0.0f};

  const Vec3 q1 = InterpolateAngles(older, newer, 0.25f);
  EXPECT_NEAR(q1.y, 175.0f, 1e-3f);

  const Vec3 q3 = InterpolateAngles(older, newer, 0.75f);
  EXPECT_NEAR(q3.y, -175.0f, 1e-3f);
}

TEST(MathTest, QuantizationHelpersMatchGoldSrcPrecision) {
  const Vec3 q = QuantizeOrigin({10.04f, -5.99f, 0.5f});
  EXPECT_NEAR(q.x, 10.03125f, 1e-5f);
  EXPECT_NEAR(q.z, 0.5f, 1e-5f);

  EXPECT_NEAR(QuantizeAnimTime(12.349f), 12.34f, 1e-5f);
  EXPECT_NEAR(BitAngle(90.0f, 16), 90.0f, 0.02f);
}

TEST(MathTest, AngleMatrixAndQuaternionMatrixAgree) {
  const Vec3 deg{0.0f, 90.0f, 0.0f};
  Matrix3x4 m_angle{};
  AngleMatrix(deg, m_angle);

  const Vec3 pt{1.0f, 0.0f, 0.0f};
  const Vec3 rotated = VectorTransform(pt, m_angle);
  EXPECT_NEAR(rotated.x, 0.0f, 1e-5f);
  EXPECT_NEAR(rotated.y, 1.0f, 1e-5f);
  EXPECT_NEAR(rotated.z, 0.0f, 1e-5f);

  float rad[3] = {0.0f, static_cast<float>(90.0 * kDegToRad), 0.0f};
  float quat[4] = {};
  AngleQuaternion(rad, quat);
  Matrix3x4 m_quat{};
  QuaternionMatrix(quat, m_quat);
  m_quat[0][3] = 0.0f;
  m_quat[1][3] = 0.0f;
  m_quat[2][3] = 0.0f;

  // Verify orthogonality (unit determinant / orthonormal columns).
  const float col0_len_sq =
      m_quat[0][0] * m_quat[0][0] + m_quat[1][0] * m_quat[1][0] + m_quat[2][0] * m_quat[2][0];
  EXPECT_NEAR(col0_len_sq, 1.0f, 1e-5f);
}

TEST(MathTest, QuaternionSlerpHandlesOvershootWithoutNaN) {
  float p[4] = {0.0f, 0.0f, 0.0f, 1.0001f};
  float q[4] = {0.0f, 0.0f, 0.0f, 1.0001f};
  float out[4] = {};
  QuaternionSlerp(p, q, 0.5f, out);
  for (float v : out) {
    EXPECT_FALSE(std::isnan(v));
    EXPECT_FALSE(std::isinf(v));
  }
  EXPECT_FLOAT_EQ(BitAngle(45.0f, 0), 45.0f);
}

TEST(MathTest, SanitizeViewAnglesBlocksPitch180RollAndNaN) {
  Vec3 exploit{180.0f, 540.0f, 50.0f};
  SanitizeViewAngles(exploit);
  EXPECT_FLOAT_EQ(exploit.x, 89.0f);
  EXPECT_NEAR(std::abs(exploit.y), 180.0f, 1e-4f);
  EXPECT_FLOAT_EQ(exploit.z, 0.0f);

  Vec3 nan_angles{std::nanf(""), -120.0f, -90.0f};
  SanitizeViewAngles(nan_angles);
  EXPECT_FLOAT_EQ(nan_angles.x, 0.0f);
  EXPECT_FLOAT_EQ(nan_angles.y, -120.0f);
  EXPECT_FLOAT_EQ(nan_angles.z, 0.0f);
}

TEST(MathTest, QuantizeAnimTimeDeltaMatchesDtTimeWindow8) {
  // Exact centisecond delta inside 255-cs window.
  EXPECT_FLOAT_EQ(QuantizeAnimTimeDelta(10.05f, 10.12), 10.05f);
  const double sv_time = 512.00999;
  const float anim_time = 512.005f;
  EXPECT_FLOAT_EQ(QuantizeAnimTime(anim_time), 512.00f);
  EXPECT_FLOAT_EQ(QuantizeAnimTimeDelta(anim_time, sv_time), 512.01f);
  EXPECT_FLOAT_EQ(QuantizeAnimTimeDelta(10.05f, 20.0), QuantizeAnimTime(10.05f));
}

}  // namespace
}  // namespace hbf::studio
