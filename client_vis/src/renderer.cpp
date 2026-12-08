#include "renderer.h"

#include <windows.h>
#include <gl/GL.h>

#include <algorithm>
#include <cmath>

namespace hbf::vis {

namespace {

constexpr int kQuadFaces[6][4] = {
    {0, 4, 6, 2}, {0, 1, 5, 4}, {0, 2, 3, 1}, {7, 5, 1, 3}, {7, 3, 2, 6}, {7, 6, 4, 5},
};

constexpr int kWireEdges[12][2] = {
    {0, 1}, {1, 3}, {3, 2}, {2, 0},  // Bottom
    {4, 5}, {5, 7}, {7, 6}, {6, 4},  // Top
    {0, 4}, {1, 5}, {2, 6}, {3, 7},  // Verticals
};

void TransformPoint(const float in[3], const float mat[3][4], float out[3]) {
  out[0] = in[0] * mat[0][0] + in[1] * mat[0][1] + in[2] * mat[0][2] + mat[0][3];
  out[1] = in[0] * mat[1][0] + in[1] * mat[1][1] + in[2] * mat[1][2] + mat[1][3];
  out[2] = in[0] * mat[2][0] + in[1] * mat[2][1] + in[2] * mat[2][2] + mat[2][3];
}

bool ComputeHeadCenter(const studiohdr_t* hdr, const BoneSet& bones, float out_center[3]) {
  if (!hdr || !bones.valid || hdr->numhitboxes <= 0) {
    return false;
  }
  const auto* hitboxes = reinterpret_cast<const mstudiobbox_t*>(
      reinterpret_cast<const uint8_t*>(hdr) + hdr->hitboxindex);
  for (int i = 0; i < hdr->numhitboxes; ++i) {
    if (hitboxes[i].group != 1) {  // Head hitgroup
      continue;
    }
    const int bone = hitboxes[i].bone;
    if (bone < 0 || bone >= MAXSTUDIOBONES || !bones.has_bone[bone]) {
      return false;
    }
    const float local_center[3] = {
        0.5f * (hitboxes[i].bbmin[0] + hitboxes[i].bbmax[0]),
        0.5f * (hitboxes[i].bbmin[1] + hitboxes[i].bbmax[1]),
        0.5f * (hitboxes[i].bbmin[2] + hitboxes[i].bbmax[2]),
    };
    TransformPoint(local_center, bones.matrices[bone], out_center);
    return true;
  }
  return false;
}

}  // namespace

void HitboxRenderer::Reset() {
  white_sprite_ = nullptr;
}

void HitboxRenderer::DrawBoneSet(const cl_enginefunc_t& engine, engine_studio_api_t& studio,
                                 const studiohdr_t* hdr, const BoneSet& bones, float r, float g,
                                 float b, float alpha, bool wireframe, bool xray, float inflate) {
  if (!hdr || !bones.valid || !engine.pTriAPI || hdr->numhitboxes <= 0) {
    return;
  }

  if (!white_sprite_ && studio.Mod_ForName) {
    white_sprite_ = studio.Mod_ForName("sprites/white.spr", 1);
  }
  if (!white_sprite_) {
    return;
  }

  const auto* hitboxes = reinterpret_cast<const mstudiobbox_t*>(
      reinterpret_cast<const uint8_t*>(hdr) + hdr->hitboxindex);

  const bool is_hw = studio.IsHardware && studio.IsHardware() != 0;
  GLboolean prev_depth_test = GL_TRUE;
  GLboolean prev_depth_mask = GL_TRUE;
  if (is_hw) {
    prev_depth_test = glIsEnabled(GL_DEPTH_TEST);
    glGetBooleanv(GL_DEPTH_WRITEMASK, &prev_depth_mask);
    glDepthMask(GL_FALSE);
    if (xray) {
      glDisable(GL_DEPTH_TEST);
    }
  }

  alpha = std::clamp(alpha, 0.05f, 1.0f);
  engine.pTriAPI->SpriteTexture(white_sprite_, 0);
  engine.pTriAPI->RenderMode(kRenderTransAlpha);
  engine.pTriAPI->CullFace(TRI_NONE);

  for (int i = 0; i < hdr->numhitboxes; ++i) {
    // Skip Riot Shield hitbox (index 20 / group 8) to keep player body readable.
    if (hitboxes[i].group == 8 || i == 20) {
      continue;
    }
    const int bone = hitboxes[i].bone;
    if (bone < 0 || bone >= MAXSTUDIOBONES || !bones.has_bone[bone]) {
      continue;
    }

    const float bmin[3] = {
        hitboxes[i].bbmin[0] - inflate,
        hitboxes[i].bbmin[1] - inflate,
        hitboxes[i].bbmin[2] - inflate,
    };
    const float bmax[3] = {
        hitboxes[i].bbmax[0] + inflate,
        hitboxes[i].bbmax[1] + inflate,
        hitboxes[i].bbmax[2] + inflate,
    };

    float corners[8][3];
    for (int j = 0; j < 8; ++j) {
      const float local[3] = {
          (j & 1) ? bmin[0] : bmax[0],
          (j & 2) ? bmin[1] : bmax[1],
          (j & 4) ? bmin[2] : bmax[2],
      };
      TransformPoint(local, bones.matrices[bone], corners[j]);
    }

    // Highlight head hitbox slightly brighter for immediate visual comparison.
    const float head_boost = (hitboxes[i].group == 1) ? 1.25f : 1.0f;
    const float fill_alpha = std::min(1.0f, alpha * head_boost);

    engine.pTriAPI->Begin(TRI_QUADS);
    engine.pTriAPI->Color4f(r, g, b, fill_alpha);
    for (const auto& face : kQuadFaces) {
      engine.pTriAPI->Vertex3fv(corners[face[0]]);
      engine.pTriAPI->Vertex3fv(corners[face[1]]);
      engine.pTriAPI->Vertex3fv(corners[face[2]]);
      engine.pTriAPI->Vertex3fv(corners[face[3]]);
    }
    engine.pTriAPI->End();

    if (wireframe) {
      engine.pTriAPI->Begin(TRI_LINES);
      engine.pTriAPI->Color4f(r, g, b, std::min(1.0f, fill_alpha + 0.50f));
      for (const auto& edge : kWireEdges) {
        engine.pTriAPI->Vertex3fv(corners[edge[0]]);
        engine.pTriAPI->Vertex3fv(corners[edge[1]]);
      }
      engine.pTriAPI->End();
    }
  }

  engine.pTriAPI->RenderMode(kRenderNormal);
  if (is_hw) {
    glDepthMask(prev_depth_mask);
    if (prev_depth_test) {
      glEnable(GL_DEPTH_TEST);
    } else {
      glDisable(GL_DEPTH_TEST);
    }
  }
}

float HitboxRenderer::ComputeHeadDelta(const studiohdr_t* hdr, const BoneSet& a, const BoneSet& b) {
  float ca[3] = {};
  float cb[3] = {};
  if (!ComputeHeadCenter(hdr, a, ca) || !ComputeHeadCenter(hdr, b, cb)) {
    return -1.0f;
  }
  const float dx = ca[0] - cb[0];
  const float dy = ca[1] - cb[1];
  const float dz = ca[2] - cb[2];
  return std::sqrt(dx * dx + dy * dy + dz * dz);
}

}  // namespace hbf::vis
