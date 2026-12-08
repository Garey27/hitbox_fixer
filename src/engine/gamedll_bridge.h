#ifndef HBF_ENGINE_GAMEDLL_BRIDGE_H_
#define HBF_ENGINE_GAMEDLL_BRIDGE_H_

#include <optional>

#include "core/sdk.h"
#include "memory/inline_hook.h"
#include "memory/module.h"

namespace hbf::engine {

enum class GameType {
  kUnknown,
  kCStrike,
  kCZero,
  kHalfLife,
  kAdrenalineGamer,
};

using StudioSetupBonesFn = void (*)(const model_t* model, float frame, int sequence,
                                    const vec_t* angles, const vec_t* origin,
                                    const byte* controller, const byte* blending, int bone,
                                    const edict_t* edict);

class GameDllBridge {
 public:
  bool Init(StudioSetupBonesFn custom_setup_bones);
  void EnsureBlendingHooked();
  void Shutdown();

  GameType game_type() const { return game_type_; }
  const char* GameTypeTag() const {
    switch (game_type_) {
      case GameType::kCStrike:
        return "CS";
      case GameType::kCZero:
        return "CZ";
      case GameType::kAdrenalineGamer:
        return "AG";
      case GameType::kHalfLife:
        return "HL";
      default:
        return "Unknown";
    }
  }
  bool IsCounterStrike() const {
    return game_type_ == GameType::kCStrike || game_type_ == GameType::kCZero;
  }
  bool IsHalfLifeFamily() const {
    return game_type_ == GameType::kHalfLife || game_type_ == GameType::kAdrenalineGamer;
  }
  bool HasReGameDll() const { return regame_api_ != nullptr; }

  const server_studio_api_t& studio_api() const { return studio_api_; }
  const sv_blending_interface_t& orig_blending_interface() const {
    return orig_blending_interface_;
  }
  float (*rotation_matrix() const)[3][4] { return rotation_matrix_; }
  float (*bone_transform() const)[128][3][4] { return bone_transform_; }

  bool IsBlendingHooked() const { return blending_installed_; }

 private:
  static int HookedServerGetBlendingInterface(int version, sv_blending_interface_t** ppinterface,
                                              engine_studio_api_t* pstudio, float* rotationmatrix,
                                              float* bonetransform);

  bool DetectGameType();
  std::optional<memory::Module> FindGameModule() const;
  void TryInitReGameDll(const memory::Module& game_module);
  bool TryResolveEngineBlendingSymbols();

  GameType game_type_ = GameType::kUnknown;
  IReGameApi* regame_api_ = nullptr;
  memory::InlineHook blending_iface_hook_;

  StudioSetupBonesFn custom_setup_bones_ = nullptr;
  sv_blending_interface_t** pp_interface_ = nullptr;
  sv_blending_interface_t* orig_interface_ptr_ = nullptr;
  sv_blending_interface_t orig_blending_interface_{};
  sv_blending_interface_t custom_blending_interface_{};
  server_studio_api_t* engine_studio_api_ptr_ = nullptr;
  server_studio_api_t studio_api_{};
  float (*rotation_matrix_)[3][4] = nullptr;
  float (*bone_transform_)[128][3][4] = nullptr;
  bool blending_installed_ = false;
  bool using_engine_blending_ = false;

  static GameDllBridge* active_instance_;
};

}  // namespace hbf::engine

#endif  // HBF_ENGINE_GAMEDLL_BRIDGE_H_
