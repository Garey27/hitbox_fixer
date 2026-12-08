#ifndef HBF_STUDIO_GAIT_H_
#define HBF_STUDIO_GAIT_H_

#include <cstdint>

#include "studio/math.h"

namespace hbf::studio {

constexpr int kAnimWalkSequence = 3;
constexpr int kAnimJumpSequence = 6;
constexpr int kAnimSwim1 = 8;
constexpr int kAnimSwim2 = 9;
constexpr int kAnimFirstDeathSequence = 101;
constexpr int kStudioLoopingFlag = 1;

struct PlayerAnimState {
  Vec3 origin{};
  Vec3 angles{};
  Vec3 final_angles{};

  int model_index = 0;
  int sequence = 0;
  int gaitsequence = 0;
  float frame = 0.0f;
  float animtime = 0.0f;
  float prev_animtime = 0.0f;
  float framerate = 1.0f;

  uint8_t blending[2] = {0, 0};
  uint8_t prev_blending[2] = {0, 0};
  uint8_t prev_seq_blending[2] = {0, 0};

  uint8_t controller[4] = {127, 127, 127, 127};
  uint8_t prev_controller[4] = {127, 127, 127, 127};

  int prev_sequence = 0;
  float prev_frame = 0.0f;
  float sequence_time = 0.0f;

  float gaitframe = 0.0f;
  float gaityaw = 0.0f;
  Vec3 prev_gait_origin{};
  float gait_movement = 0.0f;
  float yaw_modifier = 0.0f;
  int prev_gait_sequence = 0;

  double cl_time = 0.0;
  double cl_old_time = 0.0;
  float estimated_frame = 0.0f;
  bool use_legacy_yaw_truncation = true;  // true = steam_legacy (<9800), false = 25th Anniv (>=9800)
  bool initialized = false;
};

// Parses the numeric engine build from a client's `sv_version` response
// (e.g. "1.1.2.7/Stdio,48,10210" -> 10210). Returns 0 if unparseable.
constexpr int kClient25thAnniversaryBuild = 9800;
int ParseClientBuildFromSvVersion(const char* sv_version);

void CsStudioPlayerBlend(int* out_blend, float* in_out_pitch);

void CsStudioEstimateGait(PlayerAnimState& state);

void CsCalculateYawBlend(PlayerAnimState& state);

void CsCalculatePitchBlend(PlayerAnimState& state);

void CsStudioProcessGait(PlayerAnimState& state, float gait_linear_movement_x, float gait_fps,
                         int gait_numframes);

float StudioEstimateFrame(const PlayerAnimState& state, float seq_fps, int seq_numframes,
                          int seq_flags);

float StudioEstimateInterpolant(const PlayerAnimState& state);

void ApplyCsSequenceAdjustments(PlayerAnimState& state, float seq_fps, int seq_numframes,
                                int seq_flags);

void Hl1StudioPlayerBlend(float blend_start, float blend_end, int* out_blend, float* in_out_pitch);

void Hl1StudioEstimateGait(PlayerAnimState& state);

void Hl1StudioProcessGait(PlayerAnimState& state, float seq_blend_start, float seq_blend_end,
                          float gait_linear_movement_x, float gait_fps, int gait_numframes);

}  // namespace hbf::studio

#endif  // HBF_STUDIO_GAIT_H_
