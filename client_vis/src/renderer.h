#ifndef HBF_CLIENT_VIS_RENDERER_H_
#define HBF_CLIENT_VIS_RENDERER_H_

#include "client_sdk.h"
#include "state.h"

namespace hbf::vis {

class HitboxRenderer {
 public:
  void Reset();

  void DrawBoneSet(const cl_enginefunc_t& engine, engine_studio_api_t& studio,
                   const studiohdr_t* hdr, const BoneSet& bones, float r, float g, float b,
                   float alpha, bool wireframe, bool xray, float inflate);

  // Computes world-space distance between the head hitbox (group == 1) centers of two BoneSets.
  // Returns -1.0f if unavailable.
  static float ComputeHeadDelta(const studiohdr_t* hdr, const BoneSet& a, const BoneSet& b);

 private:
  model_t* white_sprite_ = nullptr;
};

}  // namespace hbf::vis

#endif  // HBF_CLIENT_VIS_RENDERER_H_
