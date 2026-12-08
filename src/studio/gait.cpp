#include "studio/gait.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <cstring>

namespace hbf::studio {

int ParseClientBuildFromSvVersion(const char* sv_version) {
  if (!sv_version || sv_version[0] == '\0' || std::strcmp(sv_version, "Bad CVAR request") == 0) {
    return 0;
  }
  const char* p = std::strrchr(sv_version, ',');
  const char* num_start = p ? (p + 1) : sv_version;
  while (*num_start == ' ' || *num_start == '\t') {
    ++num_start;
  }
  if (!std::isdigit(static_cast<unsigned char>(*num_start))) {
    return 0;
  }
  const int build = std::atoi(num_start);
  return (build > 0) ? build : 0;
}

void CsStudioPlayerBlend(int* out_blend, float* in_out_pitch) {
  const int64_t scaled = static_cast<int64_t>(static_cast<double>(*in_out_pitch) * 3.0);
  const float range = static_cast<float>(static_cast<int>(scaled));
  *out_blend = static_cast<int>(scaled);

  if (range <= -45.0f) {
    *out_blend = 255;
    *in_out_pitch = 0.0f;
  } else if (range >= 45.0f) {
    *out_blend = 0;
    *in_out_pitch = 0.0f;
  } else {
    *out_blend = static_cast<int>(static_cast<int64_t>((45.0f - range) * (255.0f / 90.0f)));
    *in_out_pitch = 0.0f;
  }
}

void CsStudioEstimateGait(PlayerAnimState& state) {
  double dt = state.cl_time - state.cl_old_time;
  if (dt <= 0.0) {
    state.gait_movement = 0.0f;
    return;
  }
  if (dt > 1.0) {
    dt = 1.0;
  }

  Vec3 est_velocity = state.origin - state.prev_gait_origin;
  state.prev_gait_origin = state.origin;

  state.gait_movement = est_velocity.Length();
  if (static_cast<double>(state.gait_movement) / dt < 5.0) {
    state.gait_movement = 0.0f;
    est_velocity.x = 0.0f;
    est_velocity.y = 0.0f;
  }

  if (state.sequence >= kAnimFirstDeathSequence) {
    state.gaityaw = state.angles[kYaw];
    return;
  }

  if (est_velocity.x == 0.0f && est_velocity.y == 0.0f) {
    const double raw_yaw_diff = static_cast<double>(state.angles[kYaw]) - state.gaityaw;
    float yaw_diff = static_cast<float>(
        raw_yaw_diff - static_cast<double>(static_cast<int>(
                           360 * static_cast<int64_t>(0.0027777778 * raw_yaw_diff))));

    if (yaw_diff > 180.0f) {
      yaw_diff -= 360.0f;
    }
    if (yaw_diff < -180.0f) {
      yaw_diff += 360.0f;
    }

    double mod_yaw = std::fmod(static_cast<double>(static_cast<float>(raw_yaw_diff)), 360.0);
    if (mod_yaw < -180.0) {
      mod_yaw += 360.0;
    } else if (mod_yaw > 180.0) {
      mod_yaw -= 360.0;
    }

    if (mod_yaw > -5.0 && mod_yaw < 5.0) {
      state.yaw_modifier = 0.05f;
    }
    if (mod_yaw < -90.0 || mod_yaw > 90.0) {
      state.yaw_modifier = 3.5f;
    }

    double step = yaw_diff;
    if (dt < 0.25) {
      step *= static_cast<double>(state.yaw_modifier);
    }
    step *= dt;

    if (state.use_legacy_yaw_truncation) {
      // Pre-9800 builds truncate step to int before comparing against 0.1.
      if (std::abs(static_cast<int>(static_cast<int64_t>(step))) == 0) {
        step = 0.0;
      }
    } else {
      if (std::fabs(step) < 0.1) {
        step = 0.0;
      }
    }

    state.gaityaw = static_cast<float>(state.gaityaw + step);
    state.gaityaw = static_cast<float>(
        state.gaityaw - static_cast<double>(static_cast<int>(
                            360 * static_cast<int64_t>(state.gaityaw * 0.0027777778f))));
    state.gait_movement = 0.0f;
  } else {
    state.gaityaw = static_cast<float>(std::atan2(est_velocity.y, est_velocity.x) * kRadToDeg);
    state.gaityaw = std::clamp(state.gaityaw, -180.0f, 180.0f);
  }
}

void CsCalculateYawBlend(PlayerAnimState& state) {
  CsStudioEstimateGait(state);

  double fl_yaw = std::fmod(static_cast<double>(state.angles[kYaw]) - state.gaityaw, 360.0);
  if (fl_yaw < -180.0) {
    fl_yaw += 360.0;
  } else if (fl_yaw > 180.0) {
    fl_yaw -= 360.0;
  }

  if (state.gait_movement != 0.0f) {
    constexpr double kMaxYaw = 120.0;
    if (fl_yaw > kMaxYaw) {
      state.gaityaw -= 180.0f;
      state.gait_movement = -state.gait_movement;
      fl_yaw -= 180.0;
    } else if (fl_yaw < -kMaxYaw) {
      state.gaityaw += 180.0f;
      state.gait_movement = -state.gait_movement;
      fl_yaw += 180.0;
    }
  }

  double blend_yaw = (fl_yaw / 90.0) * 128.0 + 127.0;
  blend_yaw = std::clamp(blend_yaw, 0.0, 255.0);

  state.blending[0] = static_cast<uint8_t>(static_cast<int64_t>(255.0 - blend_yaw));
  state.prev_blending[0] = state.blending[0];
  state.prev_seq_blending[0] = state.blending[0];

  state.angles[kYaw] = state.gaityaw;
  if (state.angles[kYaw] < 0.0f) {
    state.angles[kYaw] += 360.0f;
  }
}

void CsCalculatePitchBlend(PlayerAnimState& state) {
  int blend = 0;
  CsStudioPlayerBlend(&blend, &state.angles[kPitch]);
  state.blending[1] = static_cast<uint8_t>(std::clamp(blend, 0, 255));
  state.prev_blending[1] = state.blending[1];
  state.prev_seq_blending[1] = state.blending[1];
}

void CsStudioProcessGait(PlayerAnimState& state, float gait_linear_movement_x, float gait_fps,
                         int gait_numframes) {
  CsCalculateYawBlend(state);
  CsCalculatePitchBlend(state);

  double dt = state.cl_time - state.cl_old_time;
  if (dt < 0.0) {
    dt = 0.0;
  } else if (dt > 1.0) {
    dt = 1.0;
  }

  if (gait_numframes <= 0) {
    return;
  }

  if (gait_linear_movement_x > 0.0f) {
    state.gaitframe = static_cast<float>(static_cast<double>(state.gait_movement) /
                                             gait_linear_movement_x * gait_numframes +
                                         state.gaitframe);
  } else {
    state.gaitframe =
        static_cast<float>(static_cast<double>(state.framerate) * gait_fps * dt + state.gaitframe);
  }

  const int64_t wraps = static_cast<int64_t>(state.gaitframe / static_cast<double>(gait_numframes));
  state.gaitframe -= static_cast<float>(static_cast<int>(gait_numframes * wraps));
  if (state.gaitframe < 0.0f) {
    state.gaitframe += static_cast<float>(gait_numframes);
  }
}

float StudioEstimateFrame(const PlayerAnimState& state, float seq_fps, int seq_numframes,
                          int seq_flags) {
  double dfdt = 0.0;
  if (state.animtime <= state.cl_time) {
    dfdt = (state.cl_time - static_cast<double>(state.animtime)) *
           static_cast<double>(state.framerate) * static_cast<double>(seq_fps);
  }

  double f = 0.0;
  if (seq_numframes > 1) {
    f = static_cast<double>(seq_numframes - 1) * static_cast<double>(state.frame) * (1.0 / 256.0);
  }

  f += dfdt;

  if ((seq_flags & kStudioLoopingFlag) != 0) {
    if (seq_numframes > 1) {
      const int64_t wraps = static_cast<int64_t>(f / static_cast<double>(seq_numframes - 1));
      f -= static_cast<double>(static_cast<int>((seq_numframes - 1) * wraps));
    }
    if (f < 0.0) {
      f += static_cast<double>(seq_numframes - 1);
    }
  } else {
    const double max_f = static_cast<double>(seq_numframes) - 1.001;
    if (f >= max_f) {
      f = max_f;
    }
    if (f < 0.0) {
      f = 0.0;
    }
  }

  return static_cast<float>(f);
}

float StudioEstimateInterpolant(const PlayerAnimState& state) {
  if (static_cast<double>(state.prev_animtime) + 0.01 <= static_cast<double>(state.animtime)) {
    double dadt = (state.cl_time - static_cast<double>(state.animtime)) * 10.0;
    if (dadt > 2.0) {
      return 2.0f;
    }
    if (dadt < 0.0) {
      return 0.0f;
    }
    return static_cast<float>(dadt);
  }
  return 1.0f;
}

void ApplyCsSequenceAdjustments(PlayerAnimState& state, float seq_fps, int seq_numframes,
                                int seq_flags) {
  if (state.prev_gait_sequence != kAnimJumpSequence && state.gaitsequence == kAnimJumpSequence) {
    state.gaitframe = 0.0f;
  }
  state.prev_gait_sequence = state.gaitsequence;

  state.estimated_frame = StudioEstimateFrame(state, seq_fps, seq_numframes, seq_flags);

  if (state.gaitsequence == kAnimWalkSequence) {
    state.blending[0] = (state.blending[0] > 26) ? static_cast<uint8_t>(state.blending[0] - 26) : 0;
    state.prev_seq_blending[0] = state.blending[0];
  }
}

void Hl1StudioPlayerBlend(float blend_start, float blend_end, int* out_blend, float* in_out_pitch) {
  *out_blend = static_cast<int>(*in_out_pitch * 3.0f);
  if (static_cast<float>(*out_blend) < blend_start) {
    *in_out_pitch -= blend_start / 3.0f;
    *out_blend = 0;
  } else if (static_cast<float>(*out_blend) > blend_end) {
    *in_out_pitch -= blend_end / 3.0f;
    *out_blend = 255;
  } else {
    const float span = blend_end - blend_start;
    if (span < 0.1f) {
      *out_blend = 127;
    } else {
      *out_blend =
          static_cast<int>(255.0f * (static_cast<float>(*out_blend) - blend_start) / span);
    }
    *in_out_pitch = 0.0f;
  }
  *out_blend = std::clamp(*out_blend, 0, 255);
}

void Hl1StudioEstimateGait(PlayerAnimState& state) {
  double dt = state.cl_time - state.cl_old_time;
  if (dt <= 0.0) {
    state.gait_movement = 0.0f;
    return;
  }
  if (dt > 1.0) {
    dt = 1.0;
  }

  Vec3 est_velocity = state.origin - state.prev_gait_origin;
  state.prev_gait_origin = state.origin;

  state.gait_movement = est_velocity.Length();
  if (static_cast<double>(state.gait_movement) / dt < 5.0) {
    state.gait_movement = 0.0f;
    est_velocity.x = 0.0f;
    est_velocity.y = 0.0f;
  }

  if (est_velocity.x == 0.0f && est_velocity.y == 0.0f) {
    double yaw_diff = std::fmod(static_cast<double>(state.angles[kYaw]) - state.gaityaw, 360.0);
    if (yaw_diff > 180.0) {
      yaw_diff -= 360.0;
    } else if (yaw_diff < -180.0) {
      yaw_diff += 360.0;
    }

    if (dt < 0.25) {
      yaw_diff *= dt * 4.0;
    } else {
      yaw_diff *= dt;
    }

    state.gaityaw = static_cast<float>(std::fmod(state.gaityaw + yaw_diff, 360.0));
    state.gait_movement = 0.0f;
  } else {
    state.gaityaw = static_cast<float>(std::atan2(est_velocity.y, est_velocity.x) * kRadToDeg);
    state.gaityaw = std::clamp(state.gaityaw, -180.0f, 180.0f);
  }
}

void Hl1StudioProcessGait(PlayerAnimState& state, float seq_blend_start, float seq_blend_end,
                          float gait_linear_movement_x, float gait_fps, int gait_numframes) {
  int blend = 127;
  Hl1StudioPlayerBlend(seq_blend_start, seq_blend_end, &blend, &state.angles[kPitch]);
  state.blending[0] = static_cast<uint8_t>(blend);
  state.prev_blending[0] = state.blending[0];
  state.prev_seq_blending[0] = state.blending[0];

  Hl1StudioEstimateGait(state);

  double fl_yaw = std::fmod(static_cast<double>(state.angles[kYaw]) - state.gaityaw, 360.0);
  if (fl_yaw < -180.0) {
    fl_yaw += 360.0;
  } else if (fl_yaw > 180.0) {
    fl_yaw -= 360.0;
  }

  if (state.gait_movement != 0.0f) {
    constexpr double kMaxYaw = 120.0;
    if (fl_yaw > kMaxYaw) {
      state.gaityaw -= 180.0f;
      state.gait_movement = -state.gait_movement;
      fl_yaw -= 180.0;
    } else if (fl_yaw < -kMaxYaw) {
      state.gaityaw += 180.0f;
      state.gait_movement = -state.gait_movement;
      fl_yaw += 180.0;
    }
  }

  const double ctrl_val = std::clamp((fl_yaw / 45.0) * 128.0 + 127.0, 0.0, 255.0);
  const uint8_t ctrl_byte = static_cast<uint8_t>(ctrl_val);
  for (int i = 0; i < 4; ++i) {
    state.controller[i] = ctrl_byte;
    state.prev_controller[i] = ctrl_byte;
  }

  state.angles[kYaw] = state.gaityaw;
  if (state.angles[kYaw] < 0.0f) {
    state.angles[kYaw] += 360.0f;
  }

  double dt = state.cl_time - state.cl_old_time;
  if (dt < 0.0) {
    dt = 0.0;
  } else if (dt > 1.0) {
    dt = 1.0;
  }

  if (gait_numframes <= 0) {
    return;
  }

  if (gait_linear_movement_x > 0.0f) {
    state.gaitframe = static_cast<float>(static_cast<double>(state.gait_movement) /
                                             gait_linear_movement_x * gait_numframes +
                                         state.gaitframe);
  } else {
    state.gaitframe =
        static_cast<float>(static_cast<double>(state.framerate) * gait_fps * dt + state.gaitframe);
  }

  const int64_t wraps = static_cast<int64_t>(state.gaitframe / static_cast<double>(gait_numframes));
  state.gaitframe -= static_cast<float>(static_cast<int>(gait_numframes * wraps));
  if (state.gaitframe < 0.0f) {
    state.gaitframe += static_cast<float>(gait_numframes);
  }
}

}  // namespace hbf::studio
