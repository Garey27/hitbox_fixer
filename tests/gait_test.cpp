#include "studio/gait.h"

#include <gtest/gtest.h>

#include <cmath>
#include <limits>

namespace hbf::studio {
namespace {

TEST(GaitTest, CsStudioPlayerBlendMatchesClientDll) {
  int blend = -1;
  float pitch = 0.0f;
  CsStudioPlayerBlend(&blend, &pitch);
  EXPECT_EQ(blend, 127);
  EXPECT_FLOAT_EQ(pitch, 0.0f);

  pitch = -20.0f;  // -20 * 3 = -60 <= -45 -> 255
  CsStudioPlayerBlend(&blend, &pitch);
  EXPECT_EQ(blend, 255);
  EXPECT_FLOAT_EQ(pitch, 0.0f);

  pitch = 20.0f;  // 20 * 3 = 60 >= 45 -> 0
  CsStudioPlayerBlend(&blend, &pitch);
  EXPECT_EQ(blend, 0);
  EXPECT_FLOAT_EQ(pitch, 0.0f);
}

TEST(GaitTest, MovingPlayerSetsGaitYawFromVelocityAndFlipsOver120Deg) {
  PlayerAnimState state{};
  state.initialized = true;
  state.cl_old_time = 10.0;
  state.cl_time = 10.1;
  state.prev_gait_origin = {0.0f, 0.0f, 0.0f};
  state.origin = {-25.0f, 0.0f, 0.0f};  // Moving backwards along -X (180 deg)
  state.angles = {0.0f, 0.0f, 0.0f};    // Looking forward along +X (0 deg)
  state.sequence = 1;
  state.gaitsequence = 4;

  CsStudioProcessGait(state, /*gait_linear_movement_x=*/100.0f, /*gait_fps=*/30.0f,
                      /*gait_numframes=*/20);

  // Moving at 180 deg while looking at 0 deg triggers the < -120 deg flip:
  // gaityaw flips by +180 deg (360 == 0 mod 360) and gait_movement becomes negative.
  EXPECT_NEAR(std::fmod(state.gaityaw, 360.0f), 0.0f, 1e-3f);
  EXPECT_LT(state.gait_movement, 0.0f);
  EXPECT_GT(state.gaitframe, 0.0f);  // Wrapped into [0, numframes)
  EXPECT_LT(state.gaitframe, 20.0f);
}

TEST(GaitTest, WalkAdjustmentSubtracts26AndJumpResetsGaitFrame) {
  PlayerAnimState state{};
  state.cl_time = 5.0;
  state.animtime = 5.0f;
  state.frame = 0.0f;
  state.blending[0] = 100;
  state.gaitsequence = kAnimWalkSequence;
  state.prev_gait_sequence = 1;
  state.gaitframe = 12.5f;

  ApplyCsSequenceAdjustments(state, 30.0f, 20, kStudioLoopingFlag);
  EXPECT_EQ(state.blending[0], 74);
  EXPECT_FLOAT_EQ(state.gaitframe, 12.5f);

  state.gaitsequence = kAnimJumpSequence;
  ApplyCsSequenceAdjustments(state, 30.0f, 20, kStudioLoopingFlag);
  EXPECT_FLOAT_EQ(state.gaitframe, 0.0f);
}

TEST(GaitTest, EstimateFrameLoopsAndClampsCorrectly) {
  PlayerAnimState state{};
  state.cl_time = 2.5;
  state.animtime = 2.0f;
  state.framerate = 1.0f;
  state.frame = 0.0f;

  // 0.5s * 20 fps = 10 frames; looping with numframes=11 (period 10) -> 0.0
  const float looping = StudioEstimateFrame(state, 20.0f, 11, kStudioLoopingFlag);
  EXPECT_NEAR(looping, 0.0f, 1e-4f);

  // Non-looping clamps at numframes - 1.001
  const float clamped = StudioEstimateFrame(state, 20.0f, 6, 0);
  EXPECT_NEAR(clamped, 4.999f, 1e-3f);
}

TEST(GaitTest, StandingYawDeadzoneMatchesClientDllTruncation) {
  PlayerAnimState state{};
  state.initialized = true;
  state.cl_old_time = 10.0;
  state.cl_time = 10.01;  // dt = 0.01 (100 FPS)
  state.prev_gait_origin = {0.0f, 0.0f, 0.0f};
  state.origin = {0.0f, 0.0f, 0.0f};
  state.gaityaw = 0.0f;
  state.yaw_modifier = 3.5f;
  state.angles = {0.0f, 20.0f, 0.0f};  // step = 0.7 < 1.0 -> zeroed by legacy int truncation
  state.sequence = 1;

  CsStudioEstimateGait(state);
  EXPECT_FLOAT_EQ(state.gaityaw, 0.0f);

  // Larger yaw difference: 100 * 3.5 * 0.01 = 3.5 >= 1.0 -> advances gaityaw.
  state.cl_old_time = 10.01;
  state.cl_time = 10.02;
  state.angles = {0.0f, 100.0f, 0.0f};
  CsStudioEstimateGait(state);
  EXPECT_NEAR(state.gaityaw, 3.5f, 1e-3f);
}

TEST(GaitTest, SameTickYawBlendRecomputesFromGaitYawWithoutStaleServerBlend) {
  PlayerAnimState state{};
  state.initialized = true;
  state.cl_old_time = 10.0;
  state.cl_time = 10.0;  // dt == 0 (same tick)
  state.gaityaw = 0.0f;
  state.angles = {0.0f, 45.0f, 0.0f};
  state.blending[0] = 250;  // Stale server blend value

  CsCalculateYawBlend(state);
  // fl_yaw = +45 -> blend_yaw = (45/90)*128 + 127 = 191 -> 255 - 191 = 64
  EXPECT_EQ(state.blending[0], 64);
  EXPECT_FLOAT_EQ(state.gaityaw, 0.0f);
  EXPECT_FLOAT_EQ(state.angles[kYaw], 0.0f);
}

TEST(GaitTest, SanitizeViewAnglesClampsExploitPitchRollAndNaN) {
  Vec3 exploit{180.0f, 450.0f, 90.0f};
  SanitizeViewAngles(exploit);
  EXPECT_FLOAT_EQ(exploit.x, 89.0f);
  EXPECT_NEAR(exploit.y, 90.0f, 1e-4f);
  EXPECT_FLOAT_EQ(exploit.z, 0.0f);

  Vec3 nan_angles{std::nanf(""), std::numeric_limits<float>::infinity(), -180.0f};
  SanitizeViewAngles(nan_angles);
  EXPECT_FLOAT_EQ(nan_angles.x, 0.0f);
  EXPECT_FLOAT_EQ(nan_angles.y, 0.0f);
  EXPECT_FLOAT_EQ(nan_angles.z, 0.0f);
}

TEST(GaitTest, Hl1PlayerBlendAndProcessGaitMatchHlsdk) {
  int blend = -1;
  float pitch = 0.0f;
  Hl1StudioPlayerBlend(-45.0f, 45.0f, &blend, &pitch);
  EXPECT_EQ(blend, 127);
  EXPECT_FLOAT_EQ(pitch, 0.0f);

  pitch = 20.0f;  // 20 * 3 = 60 > 45 -> blend 255, remainder pitch = 20 - 15 = 5
  Hl1StudioPlayerBlend(-45.0f, 45.0f, &blend, &pitch);
  EXPECT_EQ(blend, 255);
  EXPECT_FLOAT_EQ(pitch, 5.0f);

  PlayerAnimState state{};
  state.initialized = true;
  state.cl_old_time = 5.0;
  state.cl_time = 5.05;
  state.prev_gait_origin = {0.0f, 0.0f, 0.0f};
  state.origin = {-20.0f, 0.0f, 0.0f};  // Moving along -X (180 deg)
  state.angles = {0.0f, 0.0f, 0.0f};    // Looking along +X (0 deg)
  state.gaitsequence = 4;

  Hl1StudioProcessGait(state, -45.0f, 45.0f, /*gait_linear_movement_x=*/100.0f, /*gait_fps=*/30.0f,
                       /*gait_numframes=*/20);
  EXPECT_EQ(state.blending[0], 127);
  EXPECT_NEAR(std::fmod(state.gaityaw, 360.0f), 0.0f, 1e-3f);
  EXPECT_LT(state.gait_movement, 0.0f);
  EXPECT_GT(state.gaitframe, 0.0f);
}

TEST(GaitTest, ParseClientBuildFromSvVersionAnd25thAnniversaryYawFormula) {
  EXPECT_EQ(ParseClientBuildFromSvVersion("1.1.2.7/Stdio,48,10210"), 10210);
  EXPECT_EQ(ParseClientBuildFromSvVersion("1.1.2.7/Stdio,48,8684"), 8684);
  EXPECT_EQ(ParseClientBuildFromSvVersion("1.1.2.7/Stdio,48,4554"), 4554);
  EXPECT_EQ(ParseClientBuildFromSvVersion("Bad CVAR request"), 0);
  EXPECT_EQ(ParseClientBuildFromSvVersion(nullptr), 0);

  PlayerAnimState state{};
  state.initialized = true;
  state.use_legacy_yaw_truncation = false;
  state.cl_old_time = 10.0;
  state.cl_time = 10.01;
  state.prev_gait_origin = {0.0f, 0.0f, 0.0f};
  state.origin = {0.0f, 0.0f, 0.0f};
  state.gaityaw = 0.0f;
  state.yaw_modifier = 3.5f;
  state.angles = {0.0f, 20.0f, 0.0f};
  state.sequence = 1;

  CsStudioEstimateGait(state);
  EXPECT_NEAR(state.gaityaw, 0.7f, 1e-3f);
}

}  // namespace
}  // namespace hbf::studio
