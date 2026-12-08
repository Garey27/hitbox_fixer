#include <cstring>

#include "core/plugin.h"
#include "core/sdk.h"
#include "core/version.h"

enginefuncs_t g_engfuncs;
globalvars_t* gpGlobals = nullptr;
meta_globals_t* gpMetaGlobals = nullptr;
gamedll_funcs_t* gpGamedllFuncs = nullptr;
mutil_funcs_t* gpMetaUtilFuncs = nullptr;

plugin_info_t Plugin_info = {
    META_INTERFACE_VERSION,
    const_cast<char*>(hbf::core::kPluginName),
    const_cast<char*>(hbf::core::kPluginVersion),
    __DATE__,
    const_cast<char*>(hbf::core::kPluginAuthor),
    const_cast<char*>(hbf::core::kPluginUrl),
    const_cast<char*>(hbf::core::kPluginLogTag),
    PT_STARTUP,
    PT_ANYTIME,
};

namespace {

int SpawnPre(edict_t* edict) {
  hbf::core::Plugin::Instance().OnSpawn(edict);
  RETURN_META_VALUE(MRES_IGNORED, 0);
}

void ClientPutInServerPost(edict_t* edict) {
  hbf::core::Plugin::Instance().OnClientPutInServer(edict);
  RETURN_META(MRES_IGNORED);
}

void ClientDisconnectPost(edict_t* edict) {
  hbf::core::Plugin::Instance().OnClientDisconnect(edict);
  RETURN_META(MRES_IGNORED);
}

void ServerActivatePost(edict_t* /*edict_list*/, int /*edict_count*/, int /*client_max*/) {
  hbf::core::Plugin::Instance().OnServerActivate();
  RETURN_META(MRES_IGNORED);
}

void ServerDeactivatePost() {
  hbf::core::Plugin::Instance().OnServerDeactivate();
  RETURN_META(MRES_IGNORED);
}

void CmdStartPre(const edict_t* player, const struct usercmd_s* cmd, unsigned int /*random_seed*/) {
  hbf::core::Plugin::Instance().OnCmdStartPre(player, const_cast<usercmd_t*>(cmd));
  RETURN_META(MRES_IGNORED);
}

void PMMovePre(struct playermove_s* ppmove, qboolean server) {
  if (server) {
    hbf::core::Plugin::Instance().OnPMMovePre(ppmove);
  }
  RETURN_META(MRES_IGNORED);
}

void PlayerPreThinkPre(edict_t* edict) {
  hbf::core::Plugin::Instance().OnPlayerPreThinkPre(edict);
  RETURN_META(MRES_IGNORED);
}

void PlayerPostThinkPre(edict_t* edict) {
  hbf::core::Plugin::Instance().OnPlayerPostThinkPre(edict);
  RETURN_META(MRES_IGNORED);
}

void PlayerPostThinkPost(edict_t* edict) {
  hbf::core::Plugin::Instance().OnPlayerPostThinkPost(edict);
  RETURN_META(MRES_IGNORED);
}

void StartFramePost() {
  hbf::core::Plugin::Instance().OnStartFramePost();
  RETURN_META(MRES_IGNORED);
}

int AddToFullPackPost(entity_state_s* state, int /*e*/, edict_t* ent, edict_t* host,
                      int /*hostflags*/, int player, unsigned char* /*p_set*/) {
  if (!META_RESULT_ORIG_RET(int)) {
    RETURN_META_VALUE(MRES_IGNORED, 0);
  }
  hbf::core::Plugin::Instance().OnAddToFullPackPost(state, ent, host, player);
  RETURN_META_VALUE(MRES_IGNORED, 0);
}

void CvarValuePre(const edict_t* ent, const char* value) {
  hbf::core::Plugin::Instance().OnCvarValue(ent, value);
  RETURN_META(MRES_IGNORED);
}

META_FUNCTIONS g_meta_functions = {
    nullptr,                  // pfnGetEntityAPI
    nullptr,                  // pfnGetEntityAPI_Post
    GetEntityAPI2,            // pfnGetEntityAPI2
    GetEntityAPI2_Post,       // pfnGetEntityAPI2_Post
    GetNewDLLFunctions,       // pfnGetNewDLLFunctions
    nullptr,                  // pfnGetNewDLLFunctions_Post
    GetEngineFunctions,       // pfnGetEngineFunctions
    GetEngineFunctions_Post,  // pfnGetEngineFunctions_Post
};

}  // namespace

extern "C" {

#if defined(_WIN32)
void WINAPI GiveFnptrsToDll(enginefuncs_t* pengfuncsFromEngine, globalvars_t* pGlobals) {
#else
HBF_DLLEXPORT void GiveFnptrsToDll(enginefuncs_t* pengfuncsFromEngine, globalvars_t* pGlobals) {
#endif
  std::memcpy(&g_engfuncs, pengfuncsFromEngine, sizeof(enginefuncs_t));
  gpGlobals = pGlobals;
}

HBF_DLLEXPORT int Meta_Query(char* /*interfaceVersion*/, plugin_info_t** pPlugInfo,
                             mutil_funcs_t* pMetaUtilFuncs) {
  *pPlugInfo = &Plugin_info;
  gpMetaUtilFuncs = pMetaUtilFuncs;
  return TRUE;
}

HBF_DLLEXPORT int Meta_Attach(PLUG_LOADTIME /*now*/, META_FUNCTIONS* pFunctionTable,
                              meta_globals_t* pMGlobals, gamedll_funcs_t* pGamedllFuncs) {
  gpMetaGlobals = pMGlobals;
  gpGamedllFuncs = pGamedllFuncs;

  if (!hbf::core::Plugin::Instance().OnMetaAttach()) {
    return FALSE;
  }

  std::memcpy(pFunctionTable, &g_meta_functions, sizeof(META_FUNCTIONS));
  return TRUE;
}

HBF_DLLEXPORT int Meta_Detach(PLUG_LOADTIME /*now*/, PL_UNLOAD_REASON /*reason*/) {
  hbf::core::Plugin::Instance().OnMetaDetach();
  return TRUE;
}

HBF_DLLEXPORT int GetEntityAPI2(DLL_FUNCTIONS* pFunctionTable, int* interfaceVersion) {
  if (!pFunctionTable) {
    return FALSE;
  }
  if (*interfaceVersion != INTERFACE_VERSION) {
    *interfaceVersion = INTERFACE_VERSION;
    return FALSE;
  }

  std::memset(pFunctionTable, 0, sizeof(DLL_FUNCTIONS));
  pFunctionTable->pfnSpawn = SpawnPre;
  pFunctionTable->pfnCmdStart = CmdStartPre;
  pFunctionTable->pfnPM_Move = PMMovePre;
  pFunctionTable->pfnPlayerPreThink = PlayerPreThinkPre;
  pFunctionTable->pfnPlayerPostThink = PlayerPostThinkPre;
  return TRUE;
}

HBF_DLLEXPORT int GetEntityAPI2_Post(DLL_FUNCTIONS* pFunctionTable, int* interfaceVersion) {
  if (!pFunctionTable) {
    return FALSE;
  }
  if (*interfaceVersion != INTERFACE_VERSION) {
    *interfaceVersion = INTERFACE_VERSION;
    return FALSE;
  }

  std::memset(pFunctionTable, 0, sizeof(DLL_FUNCTIONS));
  pFunctionTable->pfnClientPutInServer = ClientPutInServerPost;
  pFunctionTable->pfnClientDisconnect = ClientDisconnectPost;
  pFunctionTable->pfnServerActivate = ServerActivatePost;
  pFunctionTable->pfnServerDeactivate = ServerDeactivatePost;
  pFunctionTable->pfnPlayerPostThink = PlayerPostThinkPost;
  pFunctionTable->pfnStartFrame = StartFramePost;
  pFunctionTable->pfnAddToFullPack = AddToFullPackPost;
  return TRUE;
}

HBF_DLLEXPORT int GetNewDLLFunctions(NEW_DLL_FUNCTIONS* pFunctionTable, int* interfaceVersion) {
  if (!pFunctionTable) {
    return FALSE;
  }
  if (*interfaceVersion != NEW_DLL_FUNCTIONS_VERSION) {
    *interfaceVersion = NEW_DLL_FUNCTIONS_VERSION;
    return FALSE;
  }

  std::memset(pFunctionTable, 0, sizeof(NEW_DLL_FUNCTIONS));
  pFunctionTable->pfnCvarValue = CvarValuePre;
  return TRUE;
}

HBF_DLLEXPORT int GetEngineFunctions(enginefuncs_t* pengfuncsFromEngine, int* interfaceVersion) {
  if (!pengfuncsFromEngine) {
    return FALSE;
  }
  if (*interfaceVersion != ENGINE_INTERFACE_VERSION) {
    *interfaceVersion = ENGINE_INTERFACE_VERSION;
    return FALSE;
  }
  std::memset(pengfuncsFromEngine, 0, sizeof(enginefuncs_t));
  return TRUE;
}

HBF_DLLEXPORT int GetEngineFunctions_Post(enginefuncs_t* pengfuncsFromEngine,
                                          int* interfaceVersion) {
  if (!pengfuncsFromEngine) {
    return FALSE;
  }
  if (*interfaceVersion != ENGINE_INTERFACE_VERSION) {
    *interfaceVersion = ENGINE_INTERFACE_VERSION;
    return FALSE;
  }
  std::memset(pengfuncsFromEngine, 0, sizeof(enginefuncs_t));
  return TRUE;
}

}  // extern "C"
