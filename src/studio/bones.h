#ifndef HBF_STUDIO_BONES_H_
#define HBF_STUDIO_BONES_H_

#include <array>

#include "core/sdk.h"
#include "studio/gait.h"
#include "studio/math.h"

namespace hbf::studio {

class StudioBoneSolver {
 public:
  static void SetupBones(const server_studio_api_t& studio_api, const model_t* model,
                         const PlayerAnimState& state, int bone_index,
                         float (*rotation_matrix)[3][4], float (*bone_transform)[128][3][4],
                         const vec_t* engine_origin = nullptr, bool is_counter_strike = true);

  static void SetupNonPlayerBones(const server_studio_api_t& studio_api, const model_t* model,
                                  float frame, int sequence, const vec_t* angles,
                                  const vec_t* origin, const byte* controller, const byte* blending,
                                  int bone_index, const edict_t* edict, double server_time,
                                  float (*rotation_matrix)[3][4],
                                  float (*bone_transform)[128][3][4]);

  static void ComputeHitboxObbCorners(const mstudiobbox_t& bbox, const Matrix3x4 bone_matrix,
                                      std::array<Vec3, 8>* out_corners);
};

}  // namespace hbf::studio

#endif  // HBF_STUDIO_BONES_H_
