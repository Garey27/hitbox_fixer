#ifndef HBF_DEBUG_VIS_SHM_H_
#define HBF_DEBUG_VIS_SHM_H_

#include <atomic>
#include <cstdint>

namespace hbf::debug {

constexpr uint32_t kVisShmMagic = 0x48424656u;  // "HBFV"
constexpr uint32_t kVisShmVersion = 1u;
constexpr int kVisShmMaxPlayers = 32;
constexpr int kVisShmMaxBones = 32;
constexpr const char* kVisShmName = "Local\\HbfVisSharedMem_v1";

struct VisShmBone {
  uint8_t bone_index;
  uint8_t pad[3];
  float matrix[3][4];
};

struct VisShmPlayer {
  uint8_t active;
  uint8_t has_fixed;
  uint8_t has_vanilla;
  uint8_t fixed_count;
  uint8_t vanilla_count;
  uint8_t blending[2];
  uint8_t pad;
  int16_t sequence;
  int16_t gaitsequence;
  float gaitframe;
  float gaityaw;
  float gait_movement;
  float cl_time;
  float origin[3];
  VisShmBone fixed_bones[kVisShmMaxBones];
  VisShmBone vanilla_bones[kVisShmMaxBones];
};

struct VisShmBuffer {
  uint32_t magic;
  uint32_t version;
  std::atomic<uint32_t> write_seq;  // Odd while server is writing, even when consistent.
  uint32_t frame_counter;
  double server_realtime;
  int32_t host_index;
  int32_t max_players;
  VisShmPlayer players[kVisShmMaxPlayers];
};

}  // namespace hbf::debug

#endif  // HBF_DEBUG_VIS_SHM_H_
