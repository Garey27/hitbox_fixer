#ifndef HBF_CORE_SDK_H_
#define HBF_CORE_SDK_H_

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#else
#include <cstdio>
#if !defined(_vsnprintf)
#define _vsnprintf vsnprintf
#endif
#endif

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#if !defined(OBS_NONE)
#define OBS_NONE 0
#endif
#if !defined(MAX_PATH)
#define MAX_PATH 260
#endif

// clang-format off
#include <extdll.h>
#include <cbase.h>
#include <osdep.h>
#include <sdk_util.h>
#include <eiface.h>
#include <meta_api.h>
#include <regamedll_api.h>
#include <studio.h>
#include <r_studioint.h>
#include <entity_state.h>
#include <rehlds_api.h>
#include <server_static.h>
#include <struct.h>
// clang-format on

#ifdef min
#undef min
#endif
#ifdef max
#undef max
#endif
#ifdef clamp
#undef clamp
#endif

#if defined(_WIN32)
#define HBF_DLLEXPORT __declspec(dllexport)
#else
#define HBF_DLLEXPORT __attribute__((visibility("default")))
#endif

#endif  // HBF_CORE_SDK_H_
