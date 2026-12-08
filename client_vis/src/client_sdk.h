#ifndef HBF_CLIENT_VIS_CLIENT_SDK_H_
#define HBF_CLIENT_VIS_CLIENT_SDK_H_

#include <cstdint>

// clang-format off
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <Windows.h>

#include <archtypes.h>
typedef float vec_t;
typedef vec_t vec3_t[3];
typedef vec_t vec4_t[4];
typedef unsigned char byte;
typedef int qboolean;
typedef struct rect_s {
  int left, right, top, bottom;
} wrect_t;
typedef struct model_s model_t;

#include <const.h>
#include <cvardef.h>
#include <com_model.h>
#include <entity_state.h>
#include <cl_entity.h>
#include <studio.h>
#include <r_studioint.h>
#include <triangleapi.h>
#include <cdll_int.h>

#ifndef MAX_INFO_STRING
#define MAX_INFO_STRING 256
#endif
#ifndef MAX_SCOREBOARDNAME
#define MAX_SCOREBOARDNAME 32
#endif
#ifndef MAX_QPATH
#define MAX_QPATH 64
#endif

typedef struct player_info_s {
  int userid;
  char userinfo[MAX_INFO_STRING];
  char name[MAX_SCOREBOARDNAME];
  int spectator;
  int ping;
  int packet_loss;
  char model[MAX_QPATH];
  int topcolor;
  int bottomcolor;
  int renderframe;
  int gaitsequence;
  float gaitframe;
  float gaityaw;
  vec3_t prevgaitorigin;
} player_info_t;
// clang-format on

namespace hbf::vis {

using SvcParseFn = void (*)();

struct SvcFuncEntry {
  uint8_t opcode;
  char* name;
  SvcParseFn parse_fn;
};

class StudioModelRenderer {
 public:
  virtual ~StudioModelRenderer() = default;

  double m_clTime;
  double m_clOldTime;
  int m_fDoInterp;
  int m_fGaitEstimation;
  int m_nFrameCount;

  cvar_t* m_pCvarHiModels;
  cvar_t* m_pCvarDeveloper;
  cvar_t* m_pCvarDrawEntities;

  cl_entity_t* m_pCurrentEntity;
  model_t* m_pRenderModel;
  player_info_t* m_pPlayerInfo;

  int m_nPlayerIndex;
  float m_flGaitMovement;

  studiohdr_t* m_pStudioHeader;
  mstudiobodyparts_t* m_pBodyPart;
  mstudiomodel_t* m_pSubModel;

  int m_nTopColor;
  int m_nBottomColor;

  model_t* m_pChromeSprite;

  int m_nCachedBones;
  char m_nCachedBoneNames[MAXSTUDIOBONES][32];
  float m_rgCachedBoneTransform[MAXSTUDIOBONES][3][4];
  float m_rgCachedLightTransform[MAXSTUDIOBONES][3][4];

  float m_fSoftwareXScale;
  float m_fSoftwareYScale;

  float m_vUp[3];
  float m_vRight[3];
  float m_vNormal[3];
  float m_vRenderOrigin[3];

  int* m_pStudioModelCount;
  int* m_pModelsDrawn;

  float (*m_protationmatrix)[3][4];
  float (*m_paliastransform)[3][4];

  float (*m_pbonetransform)[MAXSTUDIOBONES][3][4];
  float (*m_plighttransform)[MAXSTUDIOBONES][3][4];
};

}  // namespace hbf::vis

#endif  // HBF_CLIENT_VIS_CLIENT_SDK_H_
