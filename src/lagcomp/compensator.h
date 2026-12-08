#ifndef HBF_LAGCOMP_COMPENSATOR_H_
#define HBF_LAGCOMP_COMPENSATOR_H_

#include <array>
#include <cstdint>

#include "core/config.h"
#include "core/sdk.h"
#include "engine/engine_bridge.h"
#include "engine/gamedll_bridge.h"
#include "lagcomp/history.h"
#include "studio/gait.h"

namespace hbf::lagcomp {

constexpr int kMaxPlayers = 32;

class LagCompensator {
 public:
  void ResetAll();
  void ResetPlayer(int player_index);
  void ResetPlayerRespawn(int player_index);
  void SetHostLegacyYawTruncation(int host_index, bool use_legacy);
  void SetHostExInterp(int host_index, float ex_interp);

  void OnAddToFullPack(const engine::EngineBridge& engine, const entity_state_t* state,
                       const edict_t* target_edict, const edict_t* host_edict);
  void OnStartFrame(const engine::EngineBridge& engine, const engine::GameDllBridge& gamedll);

  void SanitizeUserCmdAngles(const core::Config& config, const edict_t* host_edict, usercmd_t* cmd);
  void SanitizePMoveAngles(const core::Config& config, struct playermove_s* ppmove);
  void SanitizePlayerAngles(const core::Config& config, edict_t* host_edict);

  void BeginCompensation(const engine::EngineBridge& engine, const engine::GameDllBridge& gamedll,
                         const core::Config& config, edict_t* host_edict);
  void ExpandBroadphaseForTraces(const engine::EngineBridge& engine, const core::Config& config,
                                 edict_t* host_edict);
  void EndCompensation(const engine::EngineBridge& engine, edict_t* host_edict);

  const studio::PlayerAnimState* GetActiveAnimState(int target_index) const;

  bool IsCompensating() const { return compensating_host_ >= 0; }
  bool HasPendingRestore() const { return compensating_host_ >= 0 || broadphase_active_; }
  int CompensatingHost() const { return compensating_host_; }

 private:
  struct SavedEntityState {
    bool saved = false;
    bool relinked_origin = false;
    bool relinked_size = false;
    bool duck_flag_modified = false;
    bool applied_ducking = false;
    studio::Vec3 orig_origin{};
    studio::Vec3 applied_origin{};
    studio::Vec3 orig_angles{};
    studio::Vec3 applied_angles{};
    studio::Vec3 orig_mins{};
    studio::Vec3 orig_maxs{};
    studio::Vec3 applied_mins{};
    studio::Vec3 applied_maxs{};
    int orig_flags = 0;
    int orig_gamestate = 0;
    int applied_gamestate = 0;
    int orig_sequence = 0;
    int applied_sequence = 0;
    int orig_gaitsequence = 0;
    int applied_gaitsequence = 0;
    float orig_frame = 0.0f;
    float applied_frame = 0.0f;
    float orig_animtime = 0.0f;
    float applied_animtime = 0.0f;
    float orig_framerate = 1.0f;
    float applied_framerate = 1.0f;
    uint8_t orig_blending[2] = {0, 0};
    uint8_t applied_blending[2] = {0, 0};
    uint8_t orig_controller[4] = {127, 127, 127, 127};
    uint8_t applied_controller[4] = {127, 127, 127, 127};
  };

  struct HostState {
    SentFrameHistory sent_frames{};
    std::array<PlayerHistoryBuffer, kMaxPlayers> target_history{};
    std::array<studio::PlayerAnimState, kMaxPlayers> target_anim{};
    double last_cmd_time = 0.0;
    float ex_interp = 0.0f;
    bool use_legacy_yaw_truncation = true;
  };

  void AdvanceAnimState(const engine::EngineBridge& engine, const engine::GameDllBridge& gamedll,
                        int target_index, const EntitySnapshot& snap, double cl_time,
                        double frame_dt, studio::PlayerAnimState& state);
  void RestoreBroadphase(const engine::EngineBridge& engine,
                         const std::array<bool, kMaxPlayers>* relinked_by_saved);

  struct BroadphaseBackup {
    bool expanded = false;
    studio::Vec3 orig_absmin{};
    studio::Vec3 orig_absmax{};
    studio::Vec3 applied_absmin{};
    studio::Vec3 applied_absmax{};
  };

  std::array<HostState, kMaxPlayers> hosts_{};
  std::array<studio::PlayerAnimState, kMaxPlayers> server_anim_{};
  std::array<studio::PlayerAnimState, kMaxPlayers> active_anim_{};
  std::array<bool, kMaxPlayers> active_anim_valid_{};
  std::array<bool, kMaxPlayers> player_alive_{};
  std::array<SavedEntityState, kMaxPlayers> saved_entities_{};
  std::array<BroadphaseBackup, kMaxPlayers> broadphase_backups_{};
  double last_server_time_ = 0.0;
  int compensating_host_ = -1;
  bool broadphase_active_ = false;
};

}  // namespace hbf::lagcomp

#endif  // HBF_LAGCOMP_COMPENSATOR_H_
