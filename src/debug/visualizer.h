#ifndef HBF_DEBUG_VISUALIZER_H_
#define HBF_DEBUG_VISUALIZER_H_

#include "core/sdk.h"
#include "studio/math.h"

namespace hbf::debug {

class HitboxVisualizer {
 public:
  void Reset();
  void OnPrecache();
  void DrawPlayerHitboxes(edict_t* viewer, const studiohdr_t* hdr,
                          const float (*bone_transform)[128][3][4], int debug_mode,
                          int life_tenths = 2);

 private:
  void DrawLine(edict_t* viewer, const studio::Vec3& start, const studio::Vec3& end, int r, int g,
                int b, int life_tenths) const;

  int beam_sprite_index_ = 0;
  double last_draw_time_ = 0.0;
};

}  // namespace hbf::debug

#endif  // HBF_DEBUG_VISUALIZER_H_
