#include "protocol/vis_protocol.h"

#include <lz4.h>

#include <algorithm>
#include <cmath>
#include <cstring>

namespace hbf::protocol {

namespace {

class ByteWriter {
 public:
  void WriteU8(uint8_t v) { buf_.push_back(v); }
  void WriteI16(int16_t v) { WritePod(v); }
  void WriteF32(float v) { WritePod(v); }

  void WriteBytes(const void* data, size_t size) {
    const auto* bytes = static_cast<const uint8_t*>(data);
    buf_.insert(buf_.end(), bytes, bytes + size);
  }

  const std::vector<uint8_t>& data() const { return buf_; }

 private:
  template <typename T>
  void WritePod(const T& v) {
    WriteBytes(&v, sizeof(T));
  }

  std::vector<uint8_t> buf_;
};

class ByteReader {
 public:
  ByteReader(const uint8_t* data, size_t size) : data_(data), size_(size) {}

  bool ReadU8(uint8_t* out) { return ReadPod(out); }
  bool ReadI16(int16_t* out) { return ReadPod(out); }
  bool ReadF32(float* out) { return ReadPod(out); }

  bool ReadBytes(void* out, size_t count) {
    if (count > size_ - pos_) {
      return false;
    }
    std::memcpy(out, data_ + pos_, count);
    pos_ += count;
    return true;
  }

 private:
  template <typename T>
  bool ReadPod(T* out) {
    return ReadBytes(out, sizeof(T));
  }

  const uint8_t* data_ = nullptr;
  size_t size_ = 0;
  size_t pos_ = 0;
};

// Converts an orthonormal 3x3 rotation matrix to a unit quaternion with w >= 0.
void MatrixToUnitQuat(const float m[3][4], float q[4]) {
  const float trace = m[0][0] + m[1][1] + m[2][2];
  if (trace > 0.0f) {
    const float s = std::sqrt(trace + 1.0f) * 2.0f;
    q[3] = 0.25f * s;
    q[0] = (m[2][1] - m[1][2]) / s;
    q[1] = (m[0][2] - m[2][0]) / s;
    q[2] = (m[1][0] - m[0][1]) / s;
  } else if (m[0][0] > m[1][1] && m[0][0] > m[2][2]) {
    const float s = std::sqrt(std::max(1e-6f, 1.0f + m[0][0] - m[1][1] - m[2][2])) * 2.0f;
    q[3] = (m[2][1] - m[1][2]) / s;
    q[0] = 0.25f * s;
    q[1] = (m[0][1] + m[1][0]) / s;
    q[2] = (m[0][2] + m[2][0]) / s;
  } else if (m[1][1] > m[2][2]) {
    const float s = std::sqrt(std::max(1e-6f, 1.0f + m[1][1] - m[0][0] - m[2][2])) * 2.0f;
    q[3] = (m[0][2] - m[2][0]) / s;
    q[0] = (m[0][1] + m[1][0]) / s;
    q[1] = 0.25f * s;
    q[2] = (m[1][2] + m[2][1]) / s;
  } else {
    const float s = std::sqrt(std::max(1e-6f, 1.0f + m[2][2] - m[0][0] - m[1][1])) * 2.0f;
    q[3] = (m[1][0] - m[0][1]) / s;
    q[0] = (m[0][2] + m[2][0]) / s;
    q[1] = (m[1][2] + m[2][1]) / s;
    q[2] = 0.25f * s;
  }

  const float len = std::sqrt(q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3]);
  if (len > 1e-6f) {
    const float inv = (q[3] < 0.0f) ? (-1.0f / len) : (1.0f / len);
    q[0] *= inv;
    q[1] *= inv;
    q[2] *= inv;
    q[3] *= inv;
  } else {
    q[0] = q[1] = q[2] = 0.0f;
    q[3] = 1.0f;
  }
}

void UnitQuatToMatrix(const float q[4], const float pos[3], float m[3][4]) {
  const float x = q[0];
  const float y = q[1];
  const float z = q[2];
  const float w = q[3];

  m[0][0] = 1.0f - 2.0f * (y * y + z * z);
  m[0][1] = 2.0f * (x * y - w * z);
  m[0][2] = 2.0f * (x * z + w * y);
  m[0][3] = pos[0];

  m[1][0] = 2.0f * (x * y + w * z);
  m[1][1] = 1.0f - 2.0f * (x * x + z * z);
  m[1][2] = 2.0f * (y * z - w * x);
  m[1][3] = pos[1];

  m[2][0] = 2.0f * (x * z - w * y);
  m[2][1] = 2.0f * (y * z + w * x);
  m[2][2] = 1.0f - 2.0f * (x * x + y * y);
  m[2][3] = pos[2];
}

int16_t PackUnitFloat(float v) {
  return static_cast<int16_t>(std::lround(std::clamp(v, -1.0f, 1.0f) * 32767.0f));
}

void WriteBoneList(ByteWriter& writer, const std::vector<VisBoneEntry>& bones) {
  const uint8_t count = static_cast<uint8_t>(std::min<size_t>(bones.size(), kVisMaxBonesPerSet));
  writer.WriteU8(count);
  for (uint8_t i = 0; i < count; ++i) {
    const VisBoneEntry& b = bones[i];
    float q[4];
    MatrixToUnitQuat(b.matrix, q);
    writer.WriteU8(b.bone_index);
    writer.WriteF32(b.matrix[0][3]);
    writer.WriteF32(b.matrix[1][3]);
    writer.WriteF32(b.matrix[2][3]);
    writer.WriteI16(PackUnitFloat(q[0]));
    writer.WriteI16(PackUnitFloat(q[1]));
    writer.WriteI16(PackUnitFloat(q[2]));
  }
}

bool ReadBoneList(ByteReader& reader, std::vector<VisBoneEntry>* out_bones) {
  uint8_t count = 0;
  if (!reader.ReadU8(&count) || count > kVisMaxBonesPerSet) {
    return false;
  }
  out_bones->resize(count);
  for (uint8_t i = 0; i < count; ++i) {
    VisBoneEntry& b = (*out_bones)[i];
    float pos[3] = {};
    int16_t qx = 0;
    int16_t qy = 0;
    int16_t qz = 0;
    if (!reader.ReadU8(&b.bone_index) || !reader.ReadF32(&pos[0]) || !reader.ReadF32(&pos[1]) ||
        !reader.ReadF32(&pos[2]) || !reader.ReadI16(&qx) || !reader.ReadI16(&qy) ||
        !reader.ReadI16(&qz)) {
      return false;
    }
    float q[4];
    q[0] = static_cast<float>(qx) / 32767.0f;
    q[1] = static_cast<float>(qy) / 32767.0f;
    q[2] = static_cast<float>(qz) / 32767.0f;
    const float w_sq = std::max(0.0f, 1.0f - (q[0] * q[0] + q[1] * q[1] + q[2] * q[2]));
    q[3] = std::sqrt(w_sq);
    UnitQuatToMatrix(q, pos, b.matrix);
  }
  return true;
}

}  // namespace

bool PackVisFrame(const std::vector<VisPlayerPacket>& players,
                  std::vector<uint8_t>* out_compressed) {
  if (!out_compressed || players.empty()) {
    return false;
  }

  ByteWriter writer;
  writer.WriteU8(kVisProtocolVersion);
  const uint8_t player_count =
      static_cast<uint8_t>(std::min<size_t>(players.size(), kVisMaxPlayersPerFrame));
  writer.WriteU8(player_count);

  for (uint8_t i = 0; i < player_count; ++i) {
    const VisPlayerPacket& p = players[i];
    uint8_t flags = static_cast<uint8_t>(p.flags & (kVisFlagAppend | kVisFlagFinal));
    if (!p.fixed_bones.empty()) {
      flags |= kVisFlagHasFixed;
    }
    if (!p.vanilla_bones.empty()) {
      flags |= kVisFlagHasVanilla;
    }

    writer.WriteU8(p.player_index);
    writer.WriteU8(flags);
    writer.WriteI16(p.sequence);
    writer.WriteI16(p.gaitsequence);
    writer.WriteU8(p.blending[0]);
    writer.WriteU8(p.blending[1]);
    writer.WriteF32(p.gaitframe);
    writer.WriteF32(p.gaityaw);
    writer.WriteF32(p.gait_movement);
    writer.WriteF32(p.cl_time);
    writer.WriteF32(p.origin[0]);
    writer.WriteF32(p.origin[1]);
    writer.WriteF32(p.origin[2]);

    if ((flags & kVisFlagHasFixed) != 0) {
      WriteBoneList(writer, p.fixed_bones);
    }
    if ((flags & kVisFlagHasVanilla) != 0) {
      WriteBoneList(writer, p.vanilla_bones);
    }
  }

  const auto& raw = writer.data();
  if (raw.size() > kVisMaxRawPayload || raw.size() > 0xFFFFu) {
    return false;
  }

  const int max_dst = LZ4_compressBound(static_cast<int>(raw.size()));
  if (max_dst <= 0) {
    return false;
  }

  out_compressed->resize(2 + static_cast<size_t>(max_dst));
  const uint16_t raw_len = static_cast<uint16_t>(raw.size());
  std::memcpy(out_compressed->data(), &raw_len, sizeof(raw_len));

  const int compressed_bytes = LZ4_compress_default(
      reinterpret_cast<const char*>(raw.data()),
      reinterpret_cast<char*>(out_compressed->data() + 2), static_cast<int>(raw.size()), max_dst);
  if (compressed_bytes <= 0) {
    out_compressed->clear();
    return false;
  }

  const size_t total_size = 2 + static_cast<size_t>(compressed_bytes);
  if (total_size > kVisMaxCompressedPayload) {
    out_compressed->clear();
    return false;
  }
  out_compressed->resize(total_size);
  return true;
}

bool UnpackVisFrame(const uint8_t* compressed, size_t compressed_size,
                    std::vector<VisPlayerPacket>* out_players) {
  if (!compressed || !out_players || compressed_size < 3 ||
      compressed_size > kVisMaxCompressedPayload) {
    return false;
  }
  out_players->clear();

  uint16_t raw_len = 0;
  std::memcpy(&raw_len, compressed, sizeof(raw_len));
  if (raw_len == 0 || raw_len > kVisMaxRawPayload) {
    return false;
  }

  std::vector<uint8_t> raw(raw_len);
  const int decoded = LZ4_decompress_safe(
      reinterpret_cast<const char*>(compressed + 2), reinterpret_cast<char*>(raw.data()),
      static_cast<int>(compressed_size - 2), static_cast<int>(raw_len));
  if (decoded != static_cast<int>(raw_len)) {
    return false;
  }

  ByteReader reader(raw.data(), raw.size());
  uint8_t version = 0;
  uint8_t player_count = 0;
  if (!reader.ReadU8(&version) || version != kVisProtocolVersion) {
    return false;
  }
  if (!reader.ReadU8(&player_count) || player_count > kVisMaxPlayersPerFrame) {
    return false;
  }

  out_players->reserve(player_count);
  for (uint8_t i = 0; i < player_count; ++i) {
    VisPlayerPacket p;
    if (!reader.ReadU8(&p.player_index) || p.player_index >= 32 || !reader.ReadU8(&p.flags) ||
        !reader.ReadI16(&p.sequence) || !reader.ReadI16(&p.gaitsequence) ||
        !reader.ReadU8(&p.blending[0]) || !reader.ReadU8(&p.blending[1]) ||
        !reader.ReadF32(&p.gaitframe) || !reader.ReadF32(&p.gaityaw) ||
        !reader.ReadF32(&p.gait_movement) || !reader.ReadF32(&p.cl_time) ||
        !reader.ReadF32(&p.origin[0]) || !reader.ReadF32(&p.origin[1]) ||
        !reader.ReadF32(&p.origin[2])) {
      out_players->clear();
      return false;
    }

    if ((p.flags & kVisFlagHasFixed) != 0) {
      if (!ReadBoneList(reader, &p.fixed_bones)) {
        out_players->clear();
        return false;
      }
    }
    if ((p.flags & kVisFlagHasVanilla) != 0) {
      if (!ReadBoneList(reader, &p.vanilla_bones)) {
        out_players->clear();
        return false;
      }
    }
    out_players->push_back(std::move(p));
  }
  return true;
}

}  // namespace hbf::protocol
