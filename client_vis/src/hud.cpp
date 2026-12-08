#include "hud.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

namespace hbf::vis {

namespace {

float WrapYaw180(float deg) {
  float a = std::fmod(deg, 360.0f);
  if (a > 180.0f) {
    a -= 360.0f;
  } else if (a < -180.0f) {
    a += 360.0f;
  }
  return a;
}

struct HudLine {
  float r;
  float g;
  float b;
  std::string text;
};

int MeasureTextWidth(const cl_enginefunc_t& engine, const char* text, int* out_height) {
  int w = 0;
  int h = 16;
  if (engine.pfnDrawConsoleStringLen) {
    engine.pfnDrawConsoleStringLen(text, &w, &h);
  }
  if (out_height) {
    *out_height = h;
  }
  return w;
}

}  // namespace

void VisHud::Draw(const cl_enginefunc_t& engine,
                  const std::array<PlayerVisData, kMaxVisPlayers>& players, int active_target_index,
                  const VisCvars& cvars, uint32_t /*packets_received*/, bool /*shm_active*/) {
  if (!cvars.show_hud || cvars.show_hud->value == 0.0f) {
    return;
  }
  if (!engine.pfnFillRGBA || !engine.pfnDrawConsoleString || !engine.pfnDrawSetTextColor) {
    return;
  }

  int font_h = 16;
  MeasureTextWidth(engine, "Ag", &font_h);
  const int line_h = std::max(20, font_h + 6);

  std::vector<HudLine> lines;
  char buf[256];

  lines.push_back({0.25f, 1.0f, 0.45f, "Green = FIXED"});
  lines.push_back({1.0f, 0.30f, 0.30f, "Red = VANILLA"});
  lines.push_back({0.25f, 0.90f, 1.0f, "Cyan = CLIENT"});

  const bool has_target = active_target_index >= 0 && active_target_index < kMaxVisPlayers &&
                          (players[active_target_index].server_anim.valid ||
                           players[active_target_index].client_anim.valid);

  if (!has_target) {
    lines.push_back({0.75f, 0.75f, 0.80f, "Look at a bot/player (server: hbf_debug 1)"});
  } else {
    const PlayerVisData& p = players[active_target_index];
    std::snprintf(buf, sizeof(buf), "Target #%d | seq=%d gait=%d blend=(%u,%u)",
                  active_target_index + 1, p.server_anim.sequence, p.server_anim.gaitsequence,
                  static_cast<unsigned>(p.server_anim.blending[0]),
                  static_cast<unsigned>(p.server_anim.blending[1]));
    lines.push_back({0.90f, 0.90f, 0.95f, buf});

    if (p.client_anim.valid) {
      std::snprintf(buf, sizeof(buf), "Client : frame=%.2f yaw=%.1f ang=(%.1f,%.1f)",
                    p.client_anim.gaitframe, WrapYaw180(p.client_anim.gaityaw),
                    p.client_anim.angles[0], p.client_anim.angles[1]);
      lines.push_back({0.25f, 0.90f, 1.0f, buf});
    }

    if (p.server_anim.valid) {
      std::snprintf(buf, sizeof(buf), "Server : frame=%.2f yaw=%.1f move=%.2f",
                    p.server_anim.gaitframe, WrapYaw180(p.server_anim.gaityaw),
                    p.server_anim.gait_movement);
      lines.push_back({0.25f, 1.0f, 0.45f, buf});
    }

    if (p.fixed_head_delta >= 0.0f) {
      std::snprintf(buf, sizeof(buf), "Head delta (CLIENT <-> FIXED)  : %.2f u",
                    p.fixed_head_delta);
      lines.push_back({0.25f, 1.0f, 0.45f, buf});
    }

    if (p.vanilla_head_delta >= 0.0f) {
      std::snprintf(buf, sizeof(buf), "Head delta (CLIENT <-> VANILLA): %.2f u",
                    p.vanilla_head_delta);
      lines.push_back({1.0f, 0.30f, 0.30f, buf});
    }
  }

  int max_w = 260;
  for (const auto& line : lines) {
    max_w = std::max(max_w, MeasureTextWidth(engine, line.text.c_str(), nullptr));
  }

  constexpr int kX = 16;
  constexpr int kY = 16;
  constexpr int kPadX = 12;
  constexpr int kPadY = 10;
  const int box_w = max_w + kPadX * 2;
  const int box_h = static_cast<int>(lines.size()) * line_h + kPadY * 2;

  engine.pfnFillRGBA(kX, kY, box_w, box_h, 10, 14, 20, 185);

  int y = kY + kPadY;
  for (const auto& line : lines) {
    engine.pfnDrawSetTextColor(line.r, line.g, line.b);
    engine.pfnDrawConsoleString(kX + kPadX, y, const_cast<char*>(line.text.c_str()));
    y += line_h;
  }
}

}  // namespace hbf::vis
