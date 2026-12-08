#ifndef HBF_CLIENT_VIS_STATE_H_
#define HBF_CLIENT_VIS_STATE_H_

#include <array>
#include <cstdint>

#include "client_sdk.h"

namespace hbf::vis {

constexpr int kMaxVisPlayers = 32;

struct BoneSet {
  bool valid = false;
  double received_time = 0.0;
  std::array<bool, MAXSTUDIOBONES> has_bone{};
  float matrices[MAXSTUDIOBONES][3][4] = {};
};

struct ClientAnimSnapshot {
  bool valid = false;
  float gaitframe = 0.0f;
  float gaityaw = 0.0f;
  float gait_movement = 0.0f;
  float cl_time = 0.0f;
  int sequence = 0;
  int gaitsequence = 0;
  float angles[3] = {};
  float origin[3] = {};
};

struct ServerAnimSnapshot {
  bool valid = false;
  double received_time = 0.0;
  int sequence = 0;
  int gaitsequence = 0;
  uint8_t blending[2] = {0, 0};
  float gaitframe = 0.0f;
  float gaityaw = 0.0f;
  float gait_movement = 0.0f;
  float cl_time = 0.0f;
  float origin[3] = {};
};

struct PlayerVisData {
  BoneSet fixed_bones;
  BoneSet vanilla_bones;
  BoneSet staging_fixed;
  BoneSet staging_vanilla;
  bool staging_fixed_started = false;
  bool staging_vanilla_started = false;
  BoneSet client_bones;
  ClientAnimSnapshot client_anim;
  ServerAnimSnapshot server_anim;

  float fixed_head_delta = -1.0f;
  float vanilla_head_delta = -1.0f;
  double last_rendered_time = 0.0;
};

struct VisCvars {
  cvar_t* debug_vis = nullptr;
  cvar_t* show_fixed = nullptr;
  cvar_t* show_vanilla = nullptr;
  cvar_t* show_client = nullptr;
  cvar_t* wireframe = nullptr;
  cvar_t* xray = nullptr;
  cvar_t* show_hud = nullptr;
  cvar_t* alpha = nullptr;
};

}  // namespace hbf::vis

#endif  // HBF_CLIENT_VIS_STATE_H_
