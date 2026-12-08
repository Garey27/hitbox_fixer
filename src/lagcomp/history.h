#ifndef HBF_LAGCOMP_HISTORY_H_
#define HBF_LAGCOMP_HISTORY_H_

#include <array>
#include <cstddef>
#include <cstdint>

#include "studio/math.h"

namespace hbf::lagcomp {

constexpr size_t kHistoryBackup = 64;
constexpr size_t kHistoryMask = kHistoryBackup - 1;
constexpr float kTeleportAxisThreshold = 128.0f;

inline bool IsTeleportDistance(const studio::Vec3& a, const studio::Vec3& b) {
  return std::abs(a.x - b.x) > kTeleportAxisThreshold ||
         std::abs(a.y - b.y) > kTeleportAxisThreshold ||
         std::abs(a.z - b.z) > kTeleportAxisThreshold;
}

struct EntitySnapshot {
  uint32_t out_seq = 0;
  double sent_time = 0.0;    // Process realtime (SV_SetupMove clock)
  double server_time = 0.0;  // Map time gpGlobals->time / sv.time (cl.time / animtime clock)
  bool valid = false;

  studio::Vec3 origin{};
  studio::Vec3 angles{};
  studio::Vec3 mins{};
  studio::Vec3 maxs{};
  studio::Vec3 view_ofs{};

  int flags = 0;
  int usehull = 0;
  int health = 0;
  int effects = 0;
  int gamestate = 0;

  int sequence = 0;
  int gaitsequence = 0;
  float frame = 0.0f;
  float animtime = 0.0f;
  float framerate = 1.0f;

  uint8_t controller[4] = {127, 127, 127, 127};
  uint8_t blending[2] = {0, 0};
};

struct SentFrame {
  uint32_t out_seq = 0;
  double sent_time = 0.0;
  bool valid = false;
};

// Per-host outgoing packet timestamps for PVS gap detection.
class SentFrameHistory {
 public:
  void Reset();

  void Record(uint32_t out_seq, double sent_time);

  const SentFrame* FindBySequence(uint32_t out_seq) const;

 private:
  std::array<SentFrame, kHistoryBackup> ring_{};
};

class PlayerHistoryBuffer {
 public:
  void Reset();

  void Record(uint32_t out_seq, double sent_time, const EntitySnapshot& snapshot);

  // Interpolates target state at `target_time`; returns false on PVS gap, death, or teleport.
  bool Sample(uint32_t latest_out_seq, double target_time, EntitySnapshot* out_snapshot,
              float* out_frac = nullptr, const SentFrameHistory* sent_frames = nullptr,
              float* out_older_yaw = nullptr) const;

  const EntitySnapshot* FindBySequence(uint32_t out_seq) const;

 private:
  std::array<EntitySnapshot, kHistoryBackup> ring_{};
};

// Computes lag-compensation target time; uses `client_ex_interp` when positive, else `cmd_lerp_msec`.
double ComputeUnlagTargetTime(double realtime, float latency, float sv_maxunlag, int cmd_lerp_msec,
                              double next_message_interval, float sv_unlagpush,
                              float client_ex_interp = 0.0f);

}  // namespace hbf::lagcomp

#endif  // HBF_LAGCOMP_HISTORY_H_
