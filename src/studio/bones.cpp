#include "studio/bones.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace hbf::studio {

namespace {

constexpr int kNineWayBlending = 9;

mstudioanim_t* StudioGetAnim(const server_studio_api_t& studio_api, studiohdr_t* hdr,
                             const model_t* sub_model, const mstudioseqdesc_t* seqdesc) {
  if (!hdr || !sub_model || !seqdesc) {
    return nullptr;
  }

  if (seqdesc->seqgroup == 0) {
    return reinterpret_cast<mstudioanim_t*>(reinterpret_cast<byte*>(hdr) + seqdesc->animindex);
  }

  if (seqdesc->seqgroup < 0 || seqdesc->seqgroup >= hdr->numseqgroups) {
    return nullptr;
  }

  auto* seqgroup =
      reinterpret_cast<mstudioseqgroup_t*>(reinterpret_cast<byte*>(hdr) + hdr->seqgroupindex) +
      seqdesc->seqgroup;

  auto* mutable_model = const_cast<model_t*>(sub_model);
  auto* sequences = reinterpret_cast<cache_user_t*>(mutable_model->submodels);
  if (!sequences) {
    const int alloc_count = std::max(16, hdr->numseqgroups);
    sequences =
        static_cast<cache_user_t*>(studio_api.Mem_Calloc(alloc_count, sizeof(cache_user_t)));
    if (!sequences) {
      return nullptr;
    }
    mutable_model->submodels = reinterpret_cast<dmodel_t*>(sequences);
  }
  if (!studio_api.Cache_Check(&sequences[seqdesc->seqgroup])) {
    studio_api.LoadCacheFile(seqgroup->name, &sequences[seqdesc->seqgroup]);
  }
  if (!sequences[seqdesc->seqgroup].data) {
    return nullptr;
  }
  return reinterpret_cast<mstudioanim_t*>(
      reinterpret_cast<byte*>(sequences[seqdesc->seqgroup].data) + seqdesc->animindex);
}

mstudioanim_t* LookupAnimation(const server_studio_api_t& studio_api, studiohdr_t* hdr,
                               const model_t* model, const mstudioseqdesc_t* seqdesc, int index) {
  mstudioanim_t* anim = StudioGetAnim(studio_api, hdr, model, seqdesc);
  if (!anim) {
    return nullptr;
  }
  if (index >= 0 && index <= (seqdesc->numblends - 1)) {
    anim += index * hdr->numbones;
  }
  return anim;
}

void CalcBoneAdj(const studiohdr_t* hdr, float dadt, float* adj, const uint8_t* controller1,
                 const uint8_t* controller2, uint8_t mouth_open) {
  const auto* controllers = reinterpret_cast<const mstudiobonecontroller_t*>(
      reinterpret_cast<const byte*>(hdr) + hdr->bonecontrollerindex);

  const int num_controllers = std::min(hdr->numbonecontrollers, MAXSTUDIOCONTROLLERS);
  for (int j = 0; j < num_controllers; ++j) {
    const int i = controllers[j].index;
    double value = 0.0;
    if (i >= 0 && i <= 3) {
      if ((controllers[j].type & STUDIO_RLOOP) != 0) {
        if (std::abs(static_cast<int>(controller1[i]) - static_cast<int>(controller2[i])) > 128) {
          const int a = (controller1[i] + 128) % 256;
          const int b = (controller2[i] + 128) % 256;
          value =
              ((a * dadt) + (b * (1.0 - dadt)) - 128.0) * (360.0 / 256.0) + controllers[j].start;
        } else {
          value = (controller1[i] * dadt + controller2[i] * (1.0 - dadt)) * (360.0 / 256.0) +
                  controllers[j].start;
        }
      } else {
        value = (controller1[i] * dadt + controller2[i] * (1.0 - dadt)) / 255.0;
        value = std::clamp(value, 0.0, 1.0);
        value = (1.0 - value) * controllers[j].start + value * controllers[j].end;
      }
    } else {
      value = std::min(1.0, static_cast<double>(mouth_open) / 64.0);
      value = (1.0 - value) * controllers[j].start + value * controllers[j].end;
    }

    switch (controllers[j].type & STUDIO_TYPES) {
      case STUDIO_XR:
      case STUDIO_YR:
      case STUDIO_ZR:
        adj[j] = static_cast<float>(value * kDegToRad);
        break;
      case STUDIO_X:
      case STUDIO_Y:
      case STUDIO_Z:
        adj[j] = static_cast<float>(value);
        break;
      default:
        break;
    }
  }
}

void CalcBoneQuaternion(int frame, float s, const mstudiobone_t* bone, const mstudioanim_t* anim,
                        const float* adj, float* q) {
  float angle1[3];
  float angle2[3];

  for (int j = 0; j < 3; ++j) {
    if (anim->offset[j + 3] == 0) {
      angle2[j] = angle1[j] = bone->value[j + 3];
    } else {
      const auto* val = reinterpret_cast<const mstudioanimvalue_t*>(
          reinterpret_cast<const byte*>(anim) + anim->offset[j + 3]);
      int k = (frame < 0) ? 0 : frame;
      if (val->num.total < val->num.valid) {
        k = 0;
      }
      while (val->num.total <= k) {
        if (val->num.total == 0) {
          break;
        }
        k -= val->num.total;
        val += val->num.valid + 1;
        if (val->num.total < val->num.valid) {
          k = 0;
        }
      }

      if (val->num.valid > k) {
        angle1[j] = val[k + 1].value;
        if (val->num.valid > k + 1) {
          angle2[j] = val[k + 2].value;
        } else if (val->num.total > k + 1) {
          angle2[j] = angle1[j];
        } else {
          angle2[j] = val[val->num.valid + 2].value;
        }
      } else {
        angle1[j] = val[val->num.valid].value;
        if (val->num.total > k + 1) {
          angle2[j] = angle1[j];
        } else {
          angle2[j] = val[val->num.valid + 2].value;
        }
      }
      angle1[j] = bone->value[j + 3] + angle1[j] * bone->scale[j + 3];
      angle2[j] = bone->value[j + 3] + angle2[j] * bone->scale[j + 3];
    }

    const int ctrl = bone->bonecontroller[j + 3];
    if (ctrl >= 0 && ctrl < MAXSTUDIOCONTROLLERS) {
      angle1[j] += adj[ctrl];
      angle2[j] += adj[ctrl];
    }
  }

  if (!VectorCompare(angle1, angle2)) {
    float q1[4];
    float q2[4];
    AngleQuaternion(angle1, q1);
    AngleQuaternion(angle2, q2);
    QuaternionSlerp(q1, q2, s, q);
  } else {
    AngleQuaternion(angle1, q);
  }
}

void CalcBonePosition(int frame, float s, const mstudiobone_t* bone, const mstudioanim_t* anim,
                      const float* adj, float* pos) {
  for (int j = 0; j < 3; ++j) {
    pos[j] = bone->value[j];
    if (anim->offset[j] != 0) {
      const auto* val = reinterpret_cast<const mstudioanimvalue_t*>(
          reinterpret_cast<const byte*>(anim) + anim->offset[j]);
      int k = (frame < 0) ? 0 : frame;
      if (val->num.total < val->num.valid) {
        k = 0;
      }
      while (val->num.total <= k) {
        if (val->num.total == 0) {
          break;
        }
        k -= val->num.total;
        val += val->num.valid + 1;
        if (val->num.total < val->num.valid) {
          k = 0;
        }
      }

      if (val->num.valid > k) {
        if (val->num.valid > k + 1) {
          pos[j] += static_cast<float>((val[k + 1].value * (1.0 - s) + s * val[k + 2].value) *
                                       bone->scale[j]);
        } else {
          pos[j] += val[k + 1].value * bone->scale[j];
        }
      } else {
        if (val->num.total <= k + 1) {
          pos[j] += static_cast<float>(
              (val[val->num.valid].value * (1.0 - s) + s * val[val->num.valid + 2].value) *
              bone->scale[j]);
        } else {
          pos[j] += val[val->num.valid].value * bone->scale[j];
        }
      }
    }

    const int ctrl = bone->bonecontroller[j];
    if (ctrl >= 0 && ctrl < MAXSTUDIOCONTROLLERS && adj) {
      pos[j] += adj[ctrl];
    }
  }
}

void SlerpBones(const int* chain, int chain_len, float q1[][4], float pos1[][3], float q2[][4],
                float pos2[][3], float s) {
  s = std::clamp(s, 0.0f, 1.0f);
  const float s1 = 1.0f - s;

  float q3[4];
  for (int idx = 0; idx < chain_len; ++idx) {
    const int i = chain[idx];
    QuaternionSlerp(q1[i], q2[i], s, q3);
    q1[i][0] = q3[0];
    q1[i][1] = q3[1];
    q1[i][2] = q3[2];
    q1[i][3] = q3[3];

    pos1[i][0] = pos1[i][0] * s1 + pos2[i][0] * s;
    pos1[i][1] = pos1[i][1] * s1 + pos2[i][1] * s;
    pos1[i][2] = pos1[i][2] * s1 + pos2[i][2] * s;
  }
}

void CalcRotations(const studiohdr_t* hdr, const mstudiobone_t* bones, const int* chain,
                   int chain_len, float pos[][3], float q[][4], const mstudioseqdesc_t* seqdesc,
                   const mstudioanim_t* anim, float f, const PlayerAnimState& state) {
  if (!anim) {
    for (int i = chain_len - 1; i >= 0; --i) {
      const int j = chain[i];
      pos[j][0] = bones[j].value[0];
      pos[j][1] = bones[j].value[1];
      pos[j][2] = bones[j].value[2];
      AngleQuaternion(&bones[j].value[3], q[j]);
    }
    return;
  }

  if (!std::isfinite(f) || f > seqdesc->numframes - 1) {
    f = 0.0f;
  } else if (f < -0.01f) {
    f = -0.01f;
  }

  const int frame = static_cast<int>(f);
  const float s = f - static_cast<float>(frame);
  const float dadt = StudioEstimateInterpolant(state);

  float adj[MAXSTUDIOCONTROLLERS] = {};
  CalcBoneAdj(hdr, dadt, adj, state.controller, state.prev_controller, 0);

  for (int i = chain_len - 1; i >= 0; --i) {
    const int j = chain[i];
    CalcBoneQuaternion(frame, s, &bones[j], &anim[j], adj, q[j]);
    CalcBonePosition(frame, s, &bones[j], &anim[j], adj, pos[j]);
  }

  if (seqdesc->motionbone >= 0 && seqdesc->motionbone < hdr->numbones) {
    if ((seqdesc->motiontype & STUDIO_X) != 0) {
      pos[seqdesc->motionbone][0] = 0.0f;
    }
    if ((seqdesc->motiontype & STUDIO_Y) != 0) {
      pos[seqdesc->motionbone][1] = 0.0f;
    }
    if ((seqdesc->motiontype & STUDIO_Z) != 0) {
      pos[seqdesc->motionbone][2] = 0.0f;
    }
  }
}

void CalcNineWayBlend(const server_studio_api_t& studio_api, studiohdr_t* hdr, const model_t* model,
                      const mstudiobone_t* bones, const int* chain, int chain_len,
                      const mstudioseqdesc_t* seqdesc, float f, float blend_s, float blend_t,
                      const PlayerAnimState& state, float pos[][3], float q[][4], float pos2[][3],
                      float q2[][4], float pos3[][3], float q3[][4], float pos4[][3],
                      float q4[][4]) {
  int idx0 = 0;
  int idx1 = 0;
  int idx2 = 0;
  int idx3 = 0;

  if (blend_s <= 127.0f) {
    blend_s *= 2.0f;
    if (blend_t <= 127.0f) {
      blend_t *= 2.0f;
      idx0 = 0;
      idx1 = 1;
      idx2 = 3;
      idx3 = 4;
    } else {
      blend_t = 2.0f * (blend_t - 127.0f);
      idx0 = 3;
      idx1 = 4;
      idx2 = 6;
      idx3 = 7;
    }
  } else {
    blend_s = 2.0f * (blend_s - 127.0f);
    if (blend_t <= 127.0f) {
      blend_t *= 2.0f;
      idx0 = 1;
      idx1 = 2;
      idx2 = 4;
      idx3 = 5;
    } else {
      blend_t = 2.0f * (blend_t - 127.0f);
      idx0 = 4;
      idx1 = 5;
      idx2 = 7;
      idx3 = 8;
    }
  }

  CalcRotations(hdr, bones, chain, chain_len, pos, q, seqdesc,
                LookupAnimation(studio_api, hdr, model, seqdesc, idx0), f, state);
  CalcRotations(hdr, bones, chain, chain_len, pos2, q2, seqdesc,
                LookupAnimation(studio_api, hdr, model, seqdesc, idx1), f, state);
  CalcRotations(hdr, bones, chain, chain_len, pos3, q3, seqdesc,
                LookupAnimation(studio_api, hdr, model, seqdesc, idx2), f, state);
  CalcRotations(hdr, bones, chain, chain_len, pos4, q4, seqdesc,
                LookupAnimation(studio_api, hdr, model, seqdesc, idx3), f, state);

  const float s = blend_s / 255.0f;
  const float t = blend_t / 255.0f;
  SlerpBones(chain, chain_len, q, pos, q2, pos2, s);
  SlerpBones(chain, chain_len, q3, pos3, q4, pos4, s);
  SlerpBones(chain, chain_len, q, pos, q3, pos3, t);
}

}  // namespace

void StudioBoneSolver::SetupBones(const server_studio_api_t& studio_api, const model_t* model,
                                  const PlayerAnimState& state, int bone_index,
                                  float (*rotation_matrix)[3][4],
                                  float (*bone_transform)[128][3][4], const vec_t* engine_origin,
                                  bool is_counter_strike) {
  if (!model || model->type != mod_studio || !rotation_matrix || !bone_transform ||
      !studio_api.Mod_Extradata) {
    return;
  }

  auto* hdr = static_cast<studiohdr_t*>(studio_api.Mod_Extradata(const_cast<model_t*>(model)));
  if (!hdr || hdr->numbones <= 0 || hdr->numbones > MAXSTUDIOBONES || hdr->numseq <= 0) {
    return;
  }

  int sequence = state.sequence;
  if (sequence < 0 || sequence >= hdr->numseq) {
    sequence = 0;
  }

  const auto* bones =
      reinterpret_cast<const mstudiobone_t*>(reinterpret_cast<const byte*>(hdr) + hdr->boneindex);
  const auto* seqdesc = reinterpret_cast<const mstudioseqdesc_t*>(
                            reinterpret_cast<const byte*>(hdr) + hdr->seqindex) +
                        sequence;

  int chain[MAXSTUDIOBONES];
  int chain_len = 0;

  if (bone_index < -1 || bone_index >= hdr->numbones) {
    bone_index = 0;
  }

  bool in_chain[MAXSTUDIOBONES] = {};
  if (bone_index == -1) {
    chain_len = hdr->numbones;
    for (int i = 0; i < chain_len; ++i) {
      chain[(chain_len - i) - 1] = i;
      in_chain[i] = true;
    }
  } else {
    for (int i = bone_index;
         i >= 0 && i < hdr->numbones && chain_len < MAXSTUDIOBONES && !in_chain[i];
         i = bones[i].parent) {
      chain[chain_len++] = i;
      in_chain[i] = true;
    }
  }

  float pos[MAXSTUDIOBONES][3];
  float q[MAXSTUDIOBONES][4];
  float pos2[MAXSTUDIOBONES][3];
  float q2[MAXSTUDIOBONES][4];
  float pos3[MAXSTUDIOBONES][3];
  float q3[MAXSTUDIOBONES][4];
  float pos4[MAXSTUDIOBONES][3];
  float q4[MAXSTUDIOBONES][4];

  const float f = state.estimated_frame;

  if (is_counter_strike && seqdesc->numblends == kNineWayBlending) {
    CalcNineWayBlend(studio_api, hdr, model, bones, chain, chain_len, seqdesc, f,
                     static_cast<float>(state.blending[0]), static_cast<float>(state.blending[1]),
                     state, pos, q, pos2, q2, pos3, q3, pos4, q4);
  } else if (!is_counter_strike && seqdesc->numblends > 1) {
    mstudioanim_t* anim0 = LookupAnimation(studio_api, hdr, model, seqdesc, 0);
    mstudioanim_t* anim1 = LookupAnimation(studio_api, hdr, model, seqdesc, 1);
    CalcRotations(hdr, bones, chain, chain_len, pos, q, seqdesc, anim0, f, state);
    CalcRotations(hdr, bones, chain, chain_len, pos2, q2, seqdesc, anim1, f, state);
    SlerpBones(chain, chain_len, q, pos, q2, pos2, static_cast<float>(state.blending[0]) / 255.0f);
  } else {
    mstudioanim_t* anim = StudioGetAnim(studio_api, hdr, model, seqdesc);
    CalcRotations(hdr, bones, chain, chain_len, pos, q, seqdesc, anim, f, state);
  }

  // 0.2s transition blend from previous sequence.
  if (state.sequence_time > 0.0f &&
      (static_cast<double>(state.sequence_time) + 0.2 > state.cl_time) &&
      state.prev_sequence >= 0 && state.prev_sequence < hdr->numseq) {
    float pos1b[MAXSTUDIOBONES][3];
    float q1b[MAXSTUDIOBONES][4];

    const auto* prev_seqdesc = reinterpret_cast<const mstudioseqdesc_t*>(
                                   reinterpret_cast<const byte*>(hdr) + hdr->seqindex) +
                               state.prev_sequence;

    if (is_counter_strike && prev_seqdesc->numblends == kNineWayBlending) {
      CalcNineWayBlend(studio_api, hdr, model, bones, chain, chain_len, prev_seqdesc,
                       state.prev_frame, static_cast<float>(state.prev_seq_blending[0]),
                       static_cast<float>(state.prev_seq_blending[1]), state, pos1b, q1b, pos2, q2,
                       pos3, q3, pos4, q4);
    } else if (!is_counter_strike && prev_seqdesc->numblends > 1) {
      mstudioanim_t* prev_anim0 = LookupAnimation(studio_api, hdr, model, prev_seqdesc, 0);
      mstudioanim_t* prev_anim1 = LookupAnimation(studio_api, hdr, model, prev_seqdesc, 1);
      CalcRotations(hdr, bones, chain, chain_len, pos1b, q1b, prev_seqdesc, prev_anim0,
                    state.prev_frame, state);
      CalcRotations(hdr, bones, chain, chain_len, pos2, q2, prev_seqdesc, prev_anim1,
                    state.prev_frame, state);
      SlerpBones(chain, chain_len, q1b, pos1b, q2, pos2,
                 static_cast<float>(state.prev_seq_blending[0]) / 255.0f);
    } else {
      mstudioanim_t* prev_anim = StudioGetAnim(studio_api, hdr, model, prev_seqdesc);
      CalcRotations(hdr, bones, chain, chain_len, pos1b, q1b, prev_seqdesc, prev_anim,
                    state.prev_frame, state);
    }

    const float s =
        static_cast<float>(1.0 - (state.cl_time - static_cast<double>(state.sequence_time)) / 0.2);
    SlerpBones(chain, chain_len, q, pos, q1b, pos1b, s);
  }

  const bool run_gait_pass =
      is_counter_strike
          ? ((seqdesc->numblends == kNineWayBlending || state.gaitsequence != 0) &&
             sequence < kAnimFirstDeathSequence && sequence != kAnimSwim1 && sequence != kAnimSwim2)
          : (state.gaitsequence != 0);
  if (run_gait_pass) {
    int gait_seq = state.gaitsequence;
    if (gait_seq < 0 || gait_seq >= hdr->numseq) {
      gait_seq = 0;
    }

    const auto* gait_seqdesc = reinterpret_cast<const mstudioseqdesc_t*>(
                                   reinterpret_cast<const byte*>(hdr) + hdr->seqindex) +
                               gait_seq;
    mstudioanim_t* gait_anim = StudioGetAnim(studio_api, hdr, model, gait_seqdesc);
    CalcRotations(hdr, bones, chain, chain_len, pos2, q2, gait_seqdesc, gait_anim, state.gaitframe,
                  state);

    bool copy = true;
    for (int i = 0; i < hdr->numbones; ++i) {
      if (std::strcmp(bones[i].name, "Bip01 Spine") == 0) {
        copy = false;
      } else if (bones[i].parent >= 0 && bones[i].parent < hdr->numbones &&
                 std::strcmp(bones[bones[i].parent].name, "Bip01 Pelvis") == 0) {
        copy = true;
      }

      if (copy && in_chain[i]) {
        std::memcpy(pos[i], pos2[i], sizeof(pos[i]));
        std::memcpy(q[i], q2[i], sizeof(q[i]));
      }
    }
  }

  AngleMatrix(state.final_angles, *rotation_matrix);
  if (engine_origin != nullptr) {
    (*rotation_matrix)[0][3] = engine_origin[0];
    (*rotation_matrix)[1][3] = engine_origin[1];
    (*rotation_matrix)[2][3] = engine_origin[2];
  } else {
    (*rotation_matrix)[0][3] = state.origin.x;
    (*rotation_matrix)[1][3] = state.origin.y;
    (*rotation_matrix)[2][3] = state.origin.z;
  }

  Matrix3x4 bone_matrix;
  for (int i = chain_len - 1; i >= 0; --i) {
    const int j = chain[i];
    QuaternionMatrix(q[j], bone_matrix);
    bone_matrix[0][3] = pos[j][0];
    bone_matrix[1][3] = pos[j][1];
    bone_matrix[2][3] = pos[j][2];

    if (bones[j].parent == -1 || bones[j].parent < 0 || bones[j].parent >= hdr->numbones) {
      ConcatTransforms(*rotation_matrix, bone_matrix, (*bone_transform)[j]);
    } else {
      ConcatTransforms((*bone_transform)[bones[j].parent], bone_matrix, (*bone_transform)[j]);
    }
  }
}

void StudioBoneSolver::SetupNonPlayerBones(
    const server_studio_api_t& studio_api, const model_t* model, float frame, int sequence,
    const vec_t* angles, const vec_t* origin, const byte* controller, const byte* blending,
    int bone_index, const edict_t* edict, double server_time, float (*rotation_matrix)[3][4],
    float (*bone_transform)[128][3][4]) {
  if (!model || model->type != mod_studio || !angles || !origin || !rotation_matrix ||
      !bone_transform || !studio_api.Mod_Extradata) {
    return;
  }

  auto* hdr = static_cast<studiohdr_t*>(studio_api.Mod_Extradata(const_cast<model_t*>(model)));
  if (!hdr || hdr->numbones <= 0 || hdr->numbones > MAXSTUDIOBONES || hdr->numseq <= 0) {
    return;
  }

  if (sequence < 0 || sequence >= hdr->numseq) {
    sequence = 0;
  }

  const auto* bones =
      reinterpret_cast<const mstudiobone_t*>(reinterpret_cast<const byte*>(hdr) + hdr->boneindex);
  const auto* seqdesc = reinterpret_cast<const mstudioseqdesc_t*>(
                            reinterpret_cast<const byte*>(hdr) + hdr->seqindex) +
                        sequence;

  int chain[MAXSTUDIOBONES];
  int chain_len = 0;
  if (bone_index < -1 || bone_index >= hdr->numbones) {
    bone_index = 0;
  }

  bool in_chain[MAXSTUDIOBONES] = {};
  if (bone_index == -1) {
    chain_len = hdr->numbones;
    for (int i = 0; i < chain_len; ++i) {
      chain[(chain_len - i) - 1] = i;
      in_chain[i] = true;
    }
  } else {
    for (int i = bone_index;
         i >= 0 && i < hdr->numbones && chain_len < MAXSTUDIOBONES && !in_chain[i];
         i = bones[i].parent) {
      chain[chain_len++] = i;
      in_chain[i] = true;
    }
  }

  PlayerAnimState state{};
  state.cl_time = server_time;
  state.cl_old_time = server_time;
  state.frame = frame;
  state.animtime = edict ? edict->v.animtime : static_cast<float>(server_time);
  state.prev_animtime = state.animtime;
  state.framerate = edict ? edict->v.framerate : 1.0f;
  for (int i = 0; i < 4; ++i) {
    const uint8_t c = controller ? controller[i] : 127;
    state.controller[i] = c;
    state.prev_controller[i] = c;
  }
  state.blending[0] = blending ? blending[0] : 0;
  state.blending[1] = blending ? blending[1] : 0;

  // Match CStudioModelRenderer::StudioEstimateFrame using server_time - animtime.
  const float f = StudioEstimateFrame(state, seqdesc->fps, seqdesc->numframes, seqdesc->flags);

  float pos[MAXSTUDIOBONES][3];
  float q[MAXSTUDIOBONES][4];

  if (seqdesc->numblends > 1) {
    float pos2[MAXSTUDIOBONES][3];
    float q2[MAXSTUDIOBONES][4];
    mstudioanim_t* anim0 = LookupAnimation(studio_api, hdr, model, seqdesc, 0);
    mstudioanim_t* anim1 = LookupAnimation(studio_api, hdr, model, seqdesc, 1);
    CalcRotations(hdr, bones, chain, chain_len, pos, q, seqdesc, anim0, f, state);
    CalcRotations(hdr, bones, chain, chain_len, pos2, q2, seqdesc, anim1, f, state);
    SlerpBones(chain, chain_len, q, pos, q2, pos2, static_cast<float>(state.blending[0]) / 255.0f);
  } else {
    mstudioanim_t* anim = StudioGetAnim(studio_api, hdr, model, seqdesc);
    CalcRotations(hdr, bones, chain, chain_len, pos, q, seqdesc, anim, f, state);
  }

  // Note: engine SV_HullForStudioModel already negates angles[0] before calling SV_StudioSetupBones.
  const Vec3 eng_angles{angles[0], angles[1], angles[2]};
  AngleMatrix(eng_angles, *rotation_matrix);
  (*rotation_matrix)[0][3] = origin[0];
  (*rotation_matrix)[1][3] = origin[1];
  (*rotation_matrix)[2][3] = origin[2];

  Matrix3x4 bone_matrix;
  for (int i = chain_len - 1; i >= 0; --i) {
    const int j = chain[i];
    QuaternionMatrix(q[j], bone_matrix);
    bone_matrix[0][3] = pos[j][0];
    bone_matrix[1][3] = pos[j][1];
    bone_matrix[2][3] = pos[j][2];

    if (bones[j].parent == -1 || bones[j].parent < 0 || bones[j].parent >= hdr->numbones) {
      ConcatTransforms(*rotation_matrix, bone_matrix, (*bone_transform)[j]);
    } else {
      ConcatTransforms((*bone_transform)[bones[j].parent], bone_matrix, (*bone_transform)[j]);
    }
  }
}

void StudioBoneSolver::ComputeHitboxObbCorners(const mstudiobbox_t& bbox,
                                               const Matrix3x4 bone_matrix,
                                               std::array<Vec3, 8>* out_corners) {
  const Vec3 bmin{bbox.bbmin[0], bbox.bbmin[1], bbox.bbmin[2]};
  const Vec3 bmax{bbox.bbmax[0], bbox.bbmax[1], bbox.bbmax[2]};

  const Vec3 local[8] = {
      {bmin.x, bmin.y, bmin.z}, {bmax.x, bmin.y, bmin.z}, {bmax.x, bmax.y, bmin.z},
      {bmin.x, bmax.y, bmin.z}, {bmin.x, bmin.y, bmax.z}, {bmax.x, bmin.y, bmax.z},
      {bmax.x, bmax.y, bmax.z}, {bmin.x, bmax.y, bmax.z},
  };

  for (size_t i = 0; i < 8; ++i) {
    (*out_corners)[i] = VectorTransform(local[i], bone_matrix);
  }
}

}  // namespace hbf::studio
