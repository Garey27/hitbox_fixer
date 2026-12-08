#include "debug/visualizer.h"

#include <array>

#include "studio/bones.h"

namespace hbf::debug {

namespace {

constexpr int kBoxEdges[12][2] = {
    {0, 1}, {1, 2}, {2, 3}, {3, 0},  // Bottom face
    {4, 5}, {5, 6}, {6, 7}, {7, 4},  // Top face
    {0, 4}, {1, 5}, {2, 6}, {3, 7},  // Vertical edges
};

}  // namespace

void HitboxVisualizer::Reset() {
  beam_sprite_index_ = 0;
  last_draw_time_ = 0.0;
}

void HitboxVisualizer::OnPrecache() {
  if (beam_sprite_index_ <= 0) {
    beam_sprite_index_ = g_engfuncs.pfnPrecacheModel("sprites/laserbeam.spr");
  }
}

void HitboxVisualizer::DrawLine(edict_t* viewer, const studio::Vec3& start, const studio::Vec3& end,
                                int r, int g, int b, int life_tenths) const {
  if (beam_sprite_index_ <= 0 || !viewer) {
    return;
  }

  MESSAGE_BEGIN(MSG_ONE_UNRELIABLE, SVC_TEMPENTITY, nullptr, viewer);
  WRITE_BYTE(TE_BEAMPOINTS);
  WRITE_COORD(start.x);
  WRITE_COORD(start.y);
  WRITE_COORD(start.z);
  WRITE_COORD(end.x);
  WRITE_COORD(end.y);
  WRITE_COORD(end.z);
  WRITE_SHORT(beam_sprite_index_);
  WRITE_BYTE(0);            // start frame
  WRITE_BYTE(0);            // framerate
  WRITE_BYTE(life_tenths);  // life in 0.1s
  WRITE_BYTE(2);            // width
  WRITE_BYTE(0);            // noise
  WRITE_BYTE(r);
  WRITE_BYTE(g);
  WRITE_BYTE(b);
  WRITE_BYTE(200);  // brightness
  WRITE_BYTE(0);    // scroll speed
  MESSAGE_END();
}

void HitboxVisualizer::DrawPlayerHitboxes(edict_t* viewer, const studiohdr_t* hdr,
                                          const float (*bone_transform)[128][3][4], int debug_mode,
                                          int life_tenths) {
  if (!viewer || !hdr || !bone_transform || beam_sprite_index_ <= 0 || !gpGlobals) {
    return;
  }

  // Throttle to <= 20 Hz and cap hitbox count to stay well below MAX_DATAGRAM (4000 bytes).
  const double now = static_cast<double>(gpGlobals->time);
  if (now - last_draw_time_ < 0.05 && now >= last_draw_time_) {
    return;
  }
  last_draw_time_ = now;

  const auto* hitboxes =
      reinterpret_cast<const mstudiobbox_t*>(reinterpret_cast<const byte*>(hdr) + hdr->hitboxindex);

  int drawn_boxes = 0;
  const int max_boxes = (debug_mode >= 2) ? 8 : 4;

  for (int i = 0; i < hdr->numhitboxes && drawn_boxes < max_boxes; ++i) {
    const mstudiobbox_t& box = hitboxes[i];
    if (box.bone < 0 || box.bone >= hdr->numbones || box.bone >= MAXSTUDIOBONES) {
      continue;
    }

    // In mode 1, prioritize critical hitgroups (head, chest, stomach) to avoid datagram overflow.
    if (debug_mode == 1 && box.group != 1 && box.group != 2 && box.group != 3) {
      continue;
    }

    int r = 255;
    int g = 255;
    int b = 0;
    if (box.group == 1) {  // Head
      r = 255;
      g = 40;
      b = 40;
    } else if (box.group == 2 || box.group == 3) {  // Chest / Stomach
      r = 40;
      g = 255;
      b = 80;
    }

    std::array<studio::Vec3, 8> corners{};
    studio::StudioBoneSolver::ComputeHitboxObbCorners(box, (*bone_transform)[box.bone], &corners);

    for (const auto& edge : kBoxEdges) {
      DrawLine(viewer, corners[edge[0]], corners[edge[1]], r, g, b, life_tenths);
    }
    ++drawn_boxes;
  }
}

}  // namespace hbf::debug
