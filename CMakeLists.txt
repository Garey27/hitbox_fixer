cmake_minimum_required(VERSION 3.24)
set(CMAKE_POLICY_DEFAULT_CMP0091 NEW)
project(hitbox_fixer VERSION 3.0.1 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

if(MSVC)
  set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
endif()

option(HBF_BUILD_TESTS "Build unit tests" ON)
option(HBF_BUILD_CLIENT_VIS "Build Windows x86 client-side hitbox visualizer" ON)

include(FetchContent)

set(SPDLOG_BUILD_SHARED OFF CACHE BOOL "" FORCE)
set(SPDLOG_BUILD_EXAMPLE OFF CACHE BOOL "" FORCE)
set(SPDLOG_BUILD_TESTS OFF CACHE BOOL "" FORCE)
FetchContent_Declare(
  spdlog
  GIT_REPOSITORY https://github.com/gabime/spdlog.git
  GIT_TAG v1.15.0
  GIT_SHALLOW TRUE
)

set(ZYDIS_BUILD_SHARED_LIB OFF CACHE BOOL "" FORCE)
set(ZYDIS_BUILD_TOOLS OFF CACHE BOOL "" FORCE)
set(ZYDIS_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(ZYDIS_BUILD_MAN OFF CACHE BOOL "" FORCE)
set(ZYDIS_BUILD_DOXYGEN OFF CACHE BOOL "" FORCE)
set(ZYAN_FORCE_ASSERTS OFF CACHE BOOL "" FORCE)
FetchContent_Declare(
  zydis
  GIT_REPOSITORY https://github.com/zyantific/zydis.git
  GIT_TAG v4.1.0
  GIT_SHALLOW TRUE
)

FetchContent_MakeAvailable(spdlog zydis)
if(NOT TARGET Zydis::Zydis AND TARGET Zydis)
  add_library(Zydis::Zydis ALIAS Zydis)
endif()

add_library(hbf_lz4 STATIC
  third_party/lz4/lz4.c
)
target_include_directories(hbf_lz4 SYSTEM PUBLIC
  ${CMAKE_CURRENT_SOURCE_DIR}/third_party/lz4
)

add_library(hbf_core_lib STATIC
  src/memory/module.cpp
  src/memory/pattern.cpp
  src/memory/inline_hook.cpp
  src/studio/math.cpp
  src/studio/gait.cpp
  src/lagcomp/history.cpp
  src/protocol/vis_protocol.cpp
)

target_include_directories(hbf_core_lib
  PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/src
)

target_compile_definitions(hbf_core_lib
  PUBLIC
    HBF_VERSION_STR="${PROJECT_VERSION}"
)

target_link_libraries(hbf_core_lib
  PUBLIC
    Zydis::Zydis
    hbf_lz4
)

if(UNIX AND NOT APPLE)
  find_package(Threads REQUIRED)
  target_link_libraries(hbf_core_lib PUBLIC dl Threads::Threads)
endif()

set(HBF_PLUGIN_SOURCES
  src/core/config.cpp
  src/core/logger.cpp
  src/core/meta_api.cpp
  src/core/plugin.cpp
  src/engine/engine_bridge.cpp
  src/engine/gamedll_bridge.cpp
  src/studio/bones.cpp
  src/lagcomp/compensator.cpp
  src/debug/visualizer.cpp
  src/debug/vis_stream.cpp
)

if(WIN32)
  list(APPEND HBF_PLUGIN_SOURCES src/core/exports.def)
endif()

add_library(hitbox_fixer_mm SHARED ${HBF_PLUGIN_SOURCES})

target_include_directories(hitbox_fixer_mm
  PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/src
)

target_include_directories(hitbox_fixer_mm SYSTEM
  PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/third_party/sdk/cssdk/common
    ${CMAKE_CURRENT_SOURCE_DIR}/third_party/sdk/cssdk/dlls
    ${CMAKE_CURRENT_SOURCE_DIR}/third_party/sdk/cssdk/engine
    ${CMAKE_CURRENT_SOURCE_DIR}/third_party/sdk/cssdk/game_shared
    ${CMAKE_CURRENT_SOURCE_DIR}/third_party/sdk/cssdk/pm_shared
    ${CMAKE_CURRENT_SOURCE_DIR}/third_party/sdk/cssdk/public
    ${CMAKE_CURRENT_SOURCE_DIR}/third_party/sdk/metamod
)

target_link_libraries(hitbox_fixer_mm
  PRIVATE
    hbf_core_lib
    spdlog::spdlog
)

set_target_properties(hitbox_fixer_mm PROPERTIES
  PREFIX ""
  CXX_VISIBILITY_PRESET hidden
  VISIBILITY_INLINES_HIDDEN ON
)

if(UNIX AND NOT APPLE)
  set_target_properties(hitbox_fixer_mm PROPERTIES
    OUTPUT_NAME "hitbox_fixer_mm_i386"
  )
  target_link_options(hitbox_fixer_mm PRIVATE
    -nodefaultlibs
    -Wl,--as-needed
    -Wl,--exclude-libs,ALL
  )
  target_link_libraries(hitbox_fixer_mm PRIVATE
    -Wl,-Bstatic
    -Wl,--start-group
    -lstdc++
    -lgcc
    -lgcc_eh
    -Wl,--end-group
    -Wl,-Bdynamic
    -lm
    -ldl
    -lpthread
    -lc
  )
endif()

function(hbf_apply_warnings target_name)
  if(MSVC)
    target_compile_options(${target_name} PRIVATE
      /W4
      /wd4100
      /wd4201
      /wd4996
    )
    if(CMAKE_CXX_COMPILER_ID MATCHES "Clang")
      target_compile_options(${target_name} PRIVATE -Wno-unused-parameter)
    endif()
    target_compile_definitions(${target_name} PRIVATE
      _CRT_SECURE_NO_WARNINGS
      NOMINMAX
      WIN32_LEAN_AND_MEAN
    )
  else()
    target_compile_options(${target_name} PRIVATE
      -Wall
      -Wextra
      -Wno-unused-parameter
      -fno-strict-aliasing
    )
    target_compile_definitions(${target_name} PRIVATE
      LINUX
      _LINUX
      POSIX
    )
  endif()
endfunction()

hbf_apply_warnings(hbf_core_lib)
hbf_apply_warnings(hitbox_fixer_mm)

if(WIN32 AND HBF_BUILD_CLIENT_VIS)
  add_library(hitbox_vis SHARED
    client_vis/src/dllmain.cpp
    client_vis/src/hooks.cpp
    client_vis/src/renderer.cpp
    client_vis/src/hud.cpp
    client_vis/exports.def
  )

  target_include_directories(hitbox_vis
    PRIVATE
      ${CMAKE_CURRENT_SOURCE_DIR}/src
      ${CMAKE_CURRENT_SOURCE_DIR}/client_vis/src
  )

  target_include_directories(hitbox_vis SYSTEM
    PRIVATE
      ${CMAKE_CURRENT_SOURCE_DIR}/third_party/sdk/cssdk/common
      ${CMAKE_CURRENT_SOURCE_DIR}/third_party/sdk/cssdk/dlls
      ${CMAKE_CURRENT_SOURCE_DIR}/third_party/sdk/cssdk/engine
      ${CMAKE_CURRENT_SOURCE_DIR}/third_party/sdk/cssdk/game_shared
      ${CMAKE_CURRENT_SOURCE_DIR}/third_party/sdk/cssdk/pm_shared
      ${CMAKE_CURRENT_SOURCE_DIR}/third_party/sdk/cssdk/public
  )

  target_link_libraries(hitbox_vis
    PRIVATE
      hbf_core_lib
      opengl32
  )

  set_target_properties(hitbox_vis PROPERTIES
    PREFIX ""
    OUTPUT_NAME "hitbox_vis"
    SUFFIX ".asi"
  )

  hbf_apply_warnings(hitbox_vis)
endif()

if(HBF_BUILD_TESTS)
  enable_testing()
  set(gtest_force_shared_crt OFF CACHE BOOL "" FORCE)
  set(INSTALL_GTEST OFF CACHE BOOL "" FORCE)
  FetchContent_Declare(
    googletest
    GIT_REPOSITORY https://github.com/google/googletest.git
    GIT_TAG v1.15.2
    GIT_SHALLOW TRUE
  )
  FetchContent_MakeAvailable(googletest)

  add_executable(hbf_tests
    tests/math_test.cpp
    tests/pattern_test.cpp
    tests/gait_test.cpp
    tests/history_test.cpp
    tests/inline_hook_test.cpp
    tests/vis_protocol_test.cpp
  )

  target_link_libraries(hbf_tests
    PRIVATE
      hbf_core_lib
      GTest::gtest_main
  )

  hbf_apply_warnings(hbf_tests)

  include(GoogleTest)
  gtest_discover_tests(hbf_tests)
endif()
