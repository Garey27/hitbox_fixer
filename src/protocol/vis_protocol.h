#ifndef HBF_PROTOCOL_VIS_PROTOCOL_H_
#define HBF_PROTOCOL_VIS_PROTOCOL_H_

#include <cstddef>
#include <cstdint>
#include <vector>

namespace hbf::protocol {

constexpr const char* kVisUserMsgName = "HbfVis";
constexpr uint8_t kVisProtocolVersion = 2;

// Below MAX_USER_MSG_DATA (192 bytes).
constexpr size_t kVisMaxCompressedPayload = 188;
constexpr size_t kVisMaxRawPayload = 4096;
constexpr uint8_t kVisMaxPlayersPerFrame = 8;
constexpr uint8_t kVisMaxBonesPerSet = 64;

constexpr uint8_t kVisFlagHasFixed = 1u << 0;
constexpr uint8_t kVisFlagHasVanilla = 1u << 1;
constexpr uint8_t kVisFlagAppend = 1u << 2;
constexpr uint8_t kVisFlagFinal = 1u << 3;

struct VisBoneEntry {
  uint8_t bone_index = 0;
  float matrix[3][4] = {};
};

struct VisPlayerPacket {
  uint8_t player_index = 0;  // 0-based (ENTINDEX - 1)
  uint8_t flags = 0;
  int16_t sequence = 0;
  int16_t gaitsequence = 0;
  uint8_t blending[2] = {0, 0};

  float gaitframe = 0.0f;
  float gaityaw = 0.0f;
  float gait_movement = 0.0f;
  float cl_time = 0.0f;
  float origin[3] = {0.0f, 0.0f, 0.0f};

  std::vector<VisBoneEntry> fixed_bones;
  std::vector<VisBoneEntry> vanilla_bones;
};

bool PackVisFrame(const std::vector<VisPlayerPacket>& players,
                  std::vector<uint8_t>* out_compressed);

bool UnpackVisFrame(const uint8_t* compressed, size_t compressed_size,
                    std::vector<VisPlayerPacket>* out_players);

}  // namespace hbf::protocol

#endif  // HBF_PROTOCOL_VIS_PROTOCOL_H_
