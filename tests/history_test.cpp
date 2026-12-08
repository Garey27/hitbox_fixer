#include "lagcomp/history.h"

#include <gtest/gtest.h>

namespace hbf::lagcomp {
namespace {

TEST(HistoryTest, InterpolatesOriginAnglesAndSelectsDiscreteHullState) {
  PlayerHistoryBuffer buf;
  buf.Reset();

  EntitySnapshot s1{};
  s1.server_time = 12.0;
  s1.origin = {0.0f, 0.0f, 0.0f};
  s1.angles = {0.0f, 170.0f, 0.0f};
  s1.mins = {-16.0f, -16.0f, -36.0f};
  s1.maxs = {16.0f, 16.0f, 36.0f};
  s1.health = 100;
  s1.usehull = 0;
  s1.gamestate = 1;  // Shield disabled

  EntitySnapshot s2{};
  s2.server_time = 12.1;
  s2.origin = {40.0f, 0.0f, 0.0f};
  s2.angles = {0.0f, -170.0f, 0.0f};
  s2.mins = {-16.0f, -16.0f, -18.0f};
  s2.maxs = {16.0f, 16.0f, 18.0f};
  s2.health = 100;
  s2.usehull = 1;
  s2.gamestate = 0;  // Shield enabled

  // Deliberately offset process realtime (84523.x) from map time (12.x).
  buf.Record(10, 84523.0, s1);
  buf.Record(11, 84523.1, s2);

  EntitySnapshot out{};
  float frac = -1.0f;
  ASSERT_TRUE(buf.Sample(11, 84523.025, &out, &frac));
  EXPECT_NEAR(frac, 0.25f, 1e-4f);
  EXPECT_NEAR(out.server_time, 12.025, 1e-6);
  EXPECT_NEAR(out.origin.x, 10.0f, 1e-3f);
  EXPECT_NEAR(out.angles.y, 175.0f, 1e-3f);
  EXPECT_EQ(out.usehull, 0);
  EXPECT_EQ(out.gamestate, 1);

  ASSERT_TRUE(buf.Sample(11, 84523.075, &out, &frac));
  EXPECT_NEAR(frac, 0.75f, 1e-4f);
  EXPECT_NEAR(out.server_time, 12.075, 1e-6);
  EXPECT_NEAR(out.origin.x, 30.0f, 1e-3f);
  EXPECT_NEAR(out.angles.y, -175.0f, 1e-3f);
  EXPECT_EQ(out.usehull, 1);
  EXPECT_EQ(out.gamestate, 0);
  EXPECT_FLOAT_EQ(out.maxs.z, 18.0f);
}

TEST(HistoryTest, RejectsTeleportAndDeadSnapshots) {
  PlayerHistoryBuffer buf;
  buf.Reset();

  EntitySnapshot s1{};
  s1.origin = {0.0f, 0.0f, 0.0f};
  s1.health = 100;

  EntitySnapshot s_fast{};
  s_fast.origin = {80.0f, 0.0f, 0.0f};
  s_fast.health = 100;

  buf.Record(1, 1.0, s1);
  buf.Record(2, 1.1, s_fast);

  EntitySnapshot out{};
  ASSERT_TRUE(buf.Sample(2, 1.05, &out));
  EXPECT_NEAR(out.origin.x, 40.0f, 1e-3f);

  EntitySnapshot s_tp{};
  s_tp.origin = {250.0f, 0.0f, 0.0f};
  s_tp.health = 100;
  buf.Record(3, 1.2, s_tp);
  EXPECT_FALSE(buf.Sample(3, 1.15, &out));
}

TEST(HistoryTest, ComputeUnlagTargetTimeClampsLatencyAndInterp) {
  const double t = ComputeUnlagTargetTime(
      /*realtime=*/100.0, /*latency=*/0.8f, /*sv_maxunlag=*/0.5f,
      /*cmd_lerp_msec=*/150, /*next_message_interval=*/0.01, /*sv_unlagpush=*/0.0f);
  // Clamped latency = 0.5, clamped lerp = 0.1 -> 100.0 - 0.5 - 0.1 = 99.4
  EXPECT_NEAR(t, 99.4, 1e-6);
}

TEST(HistoryTest, PvsGapRejectsWhenTargetAbsentFromOlderFrame) {
  SentFrameHistory sent_frames;
  sent_frames.Reset();
  PlayerHistoryBuffer buf;
  buf.Reset();

  // Host receives 4 consecutive packets; target is out of PVS in seq 11 and 12.
  sent_frames.Record(10, 10.0);
  sent_frames.Record(11, 10.1);
  sent_frames.Record(12, 10.2);
  sent_frames.Record(13, 10.3);

  EntitySnapshot s10{};
  s10.server_time = 10.0;
  s10.origin = {0.0f, 0.0f, 0.0f};
  s10.health = 100;
  buf.Record(10, 10.0, s10);

  EntitySnapshot s13{};
  s13.server_time = 10.3;
  s13.origin = {90.0f, 0.0f, 0.0f};
  s13.health = 100;
  buf.Record(13, 10.3, s13);

  EntitySnapshot out{};
  float frac = -1.0f;
  EXPECT_FALSE(buf.Sample(13, 10.15, &out, &frac, &sent_frames));
  EXPECT_FALSE(buf.Sample(13, 10.25, &out, &frac, &sent_frames));
}

TEST(HistoryTest, PvsGapUsesOlderUninterpolatedWhenAbsentFromNewerFrame) {
  SentFrameHistory sent_frames;
  sent_frames.Reset();
  PlayerHistoryBuffer buf;
  buf.Reset();

  sent_frames.Record(10, 10.0);
  sent_frames.Record(11, 10.1);
  sent_frames.Record(12, 10.2);

  EntitySnapshot s10{};
  s10.server_time = 10.0;
  s10.origin = {20.0f, 5.0f, 0.0f};
  s10.angles = {0.0f, 45.0f, 0.0f};
  s10.health = 100;
  buf.Record(10, 10.0, s10);

  EntitySnapshot out{};
  float frac = -1.0f;
  ASSERT_TRUE(buf.Sample(12, 10.05, &out, &frac, &sent_frames));
  EXPECT_FLOAT_EQ(frac, 0.0f);
  EXPECT_FLOAT_EQ(out.origin.x, 20.0f);
  EXPECT_FLOAT_EQ(out.origin.y, 5.0f);
  EXPECT_FLOAT_EQ(out.angles.y, 45.0f);

  EXPECT_FALSE(buf.Sample(12, 10.15, &out, &frac, &sent_frames));
}

TEST(HistoryTest, PvsGapInterpolatesNormallyWhenPresentInBothBracketingFrames) {
  SentFrameHistory sent_frames;
  sent_frames.Reset();
  PlayerHistoryBuffer buf;
  buf.Reset();

  sent_frames.Record(10, 10.0);
  sent_frames.Record(11, 10.1);
  sent_frames.Record(12, 10.2);

  EntitySnapshot s10{};
  s10.server_time = 10.0;
  s10.origin = {0.0f, 0.0f, 0.0f};
  s10.health = 100;
  buf.Record(10, 10.0, s10);

  EntitySnapshot s11{};
  s11.server_time = 10.1;
  s11.origin = {40.0f, 0.0f, 0.0f};
  s11.health = 100;
  buf.Record(11, 10.1, s11);

  EntitySnapshot out{};
  float frac = -1.0f;
  ASSERT_TRUE(buf.Sample(12, 10.05, &out, &frac, &sent_frames));
  EXPECT_NEAR(frac, 0.5f, 1e-4f);
  EXPECT_NEAR(out.origin.x, 20.0f, 1e-3f);
}

TEST(HistoryTest, ComputeUnlagTargetTimeUsesClientExInterpAndFloatServerTime) {
  const double with_ex_interp = ComputeUnlagTargetTime(
      /*realtime=*/100.0, /*latency=*/0.05f, /*sv_maxunlag=*/0.5f, /*cmd_lerp_msec=*/18,
      /*next_message_interval=*/0.01, /*sv_unlagpush=*/0.0f, /*client_ex_interp=*/0.02f);
  EXPECT_NEAR(with_ex_interp, 100.0 - 0.05 - 0.02, 1e-6);

  const double clamped_high = ComputeUnlagTargetTime(100.0, 0.0f, 0.5f, 10, 0.01, 0.0f, 0.5f);
  EXPECT_NEAR(clamped_high, 99.9, 1e-6);

  PlayerHistoryBuffer buf;
  buf.Reset();
  EntitySnapshot a{};
  a.server_time = 1024.0;
  a.health = 100;
  buf.Record(1, 1024.0, a);
  EntitySnapshot b{};
  b.server_time = 1024.01;
  b.health = 100;
  buf.Record(2, 1024.01, b);

  EntitySnapshot out{};
  ASSERT_TRUE(buf.Sample(2, 1024.005, &out));
  EXPECT_DOUBLE_EQ(out.server_time, static_cast<double>(static_cast<float>(out.server_time)));
}

}  // namespace
}  // namespace hbf::lagcomp
