#include "studio/math.h"

#include <algorithm>
#include <cmath>

namespace hbf::studio {

void AngleMatrix(const Vec3& angles, Matrix3x4 out) {
  const double roll = static_cast<double>(angles[kRoll]) * kDegToRad;
  const double sy = std::sin(roll);
  const double cy = std::cos(roll);

  const double yaw = static_cast<double>(angles[kYaw]) * kDegToRad;
  const double sp = std::sin(yaw);
  const double cp = std::cos(yaw);

  const double pitch = static_cast<double>(angles[kPitch]) * kDegToRad;
  const double sr = std::sin(pitch);
  const double cr = std::cos(pitch);

  out[0][0] = static_cast<float>(cr * cp);
  out[1][0] = static_cast<float>(cr * sp);
  out[2][0] = static_cast<float>(-sr);

  out[0][1] = static_cast<float>((sy * sr) * cp - cy * sp);
  out[1][1] = static_cast<float>((sy * sr) * sp + cy * cp);
  out[2][1] = static_cast<float>(sy * cr);

  out[0][2] = static_cast<float>((cy * sr) * cp + sy * sp);
  out[1][2] = static_cast<float>((cy * sr) * sp - sy * cp);
  out[2][2] = static_cast<float>(cy * cr);

  out[0][3] = 0.0f;
  out[1][3] = 0.0f;
  out[2][3] = 0.0f;
}

void AngleQuaternion(const float* angles, float* quaternion) {
  const double half_roll = static_cast<double>(angles[kRoll]) * 0.5;
  const double sy = std::sin(half_roll);
  const double cy = std::cos(half_roll);

  const double half_yaw = static_cast<double>(angles[kYaw]) * 0.5;
  const double sp = std::sin(half_yaw);
  const double cp = std::cos(half_yaw);

  const double half_pitch = static_cast<double>(angles[kPitch]) * 0.5;
  const double sr = std::sin(half_pitch);
  const double cr = std::cos(half_pitch);

  quaternion[0] = static_cast<float>(sr * cp * cy - cr * sp * sy);
  quaternion[1] = static_cast<float>(cr * sp * cy + sr * cp * sy);
  quaternion[2] = static_cast<float>(cr * cp * sy - sr * sp * cy);
  quaternion[3] = static_cast<float>(cr * cp * cy + sr * sp * sy);
}

void QuaternionSlerp(const float* p, float* q, float t, float* qt) {
  double a = 0.0;
  double b = 0.0;
  for (int i = 0; i < 4; ++i) {
    const double diff = static_cast<double>(p[i]) - static_cast<double>(q[i]);
    const double sum = static_cast<double>(p[i]) + static_cast<double>(q[i]);
    a += diff * diff;
    b += sum * sum;
  }

  if (a > b) {
    for (int i = 0; i < 4; ++i) {
      q[i] = -q[i];
    }
  }

  const double cosom = static_cast<double>(p[0]) * q[0] + static_cast<double>(p[1]) * q[1] +
                       static_cast<double>(p[2]) * q[2] + static_cast<double>(p[3]) * q[3];

  if ((1.0 + cosom) > 0.000001) {
    float sclp = 0.0f;
    float sclq = 0.0f;
    if ((1.0 - cosom) > 0.000001) {
      const double omega = std::acos(std::clamp(cosom, -1.0, 1.0));
      const double sinom = std::sin(omega);
      if (std::abs(sinom) > 1e-6) {
        sclp = static_cast<float>(std::sin((1.0 - t) * omega) / sinom);
        sclq = static_cast<float>(std::sin(t * omega) / sinom);
      } else {
        sclp = 1.0f - t;
        sclq = t;
      }
    } else {
      sclp = 1.0f - t;
      sclq = t;
    }
    for (int i = 0; i < 4; ++i) {
      qt[i] = sclp * p[i] + sclq * q[i];
    }
  } else {
    qt[0] = -p[1];
    qt[1] = p[0];
    qt[2] = -p[3];
    qt[3] = p[2];
    const float sclp = static_cast<float>(std::sin((1.0 - t) * 0.5 * kPi));
    const float sclq = static_cast<float>(std::sin(t * 0.5 * kPi));
    for (int i = 0; i < 3; ++i) {
      qt[i] = sclp * p[i] + sclq * qt[i];
    }
  }
}

void QuaternionMatrix(const float* quaternion, Matrix3x4 out) {
  const float x = quaternion[0];
  const float y = quaternion[1];
  const float z = quaternion[2];
  const float w = quaternion[3];

  out[0][0] = 1.0f - 2.0f * y * y - 2.0f * z * z;
  out[1][0] = 2.0f * x * y + 2.0f * w * z;
  out[2][0] = 2.0f * x * z - 2.0f * w * y;

  out[0][1] = 2.0f * x * y - 2.0f * w * z;
  out[1][1] = 1.0f - 2.0f * x * x - 2.0f * z * z;
  out[2][1] = 2.0f * y * z + 2.0f * w * x;

  out[0][2] = 2.0f * x * z + 2.0f * w * y;
  out[1][2] = 2.0f * y * z - 2.0f * w * x;
  out[2][2] = 1.0f - 2.0f * x * x - 2.0f * y * y;
}

void ConcatTransforms(const Matrix3x4 in1, const Matrix3x4 in2, Matrix3x4 out) {
  for (int row = 0; row < 3; ++row) {
    out[row][0] = in1[row][0] * in2[0][0] + in1[row][1] * in2[1][0] + in1[row][2] * in2[2][0];
    out[row][1] = in1[row][0] * in2[0][1] + in1[row][1] * in2[1][1] + in1[row][2] * in2[2][1];
    out[row][2] = in1[row][0] * in2[0][2] + in1[row][1] * in2[1][2] + in1[row][2] * in2[2][2];
    out[row][3] =
        in1[row][0] * in2[0][3] + in1[row][1] * in2[1][3] + in1[row][2] * in2[2][3] + in1[row][3];
  }
}

Vec3 VectorTransform(const Vec3& in, const Matrix3x4 matrix) {
  return {
      in.x * matrix[0][0] + in.y * matrix[0][1] + in.z * matrix[0][2] + matrix[0][3],
      in.x * matrix[1][0] + in.y * matrix[1][1] + in.z * matrix[1][2] + matrix[1][3],
      in.x * matrix[2][0] + in.y * matrix[2][1] + in.z * matrix[2][2] + matrix[2][3],
  };
}

void NormalizeAngles(Vec3& angles) {
  for (int i = 0; i < 3; ++i) {
    if (!std::isfinite(angles[i])) {
      angles[i] = 0.0f;
      continue;
    }
    float a = std::fmod(angles[i], 360.0f);
    if (a > 180.0f) {
      a -= 360.0f;
    } else if (a < -180.0f) {
      a += 360.0f;
    }
    angles[i] = a;
  }
}

void SanitizeViewAngles(Vec3& view_angles) {
  NormalizeAngles(view_angles);
  view_angles[kPitch] = std::clamp(view_angles[kPitch], -89.0f, 89.0f);
  view_angles[kRoll] = 0.0f;
}

Vec3 InterpolateAngles(Vec3 start, Vec3 end, float frac) {
  NormalizeAngles(start);
  NormalizeAngles(end);

  Vec3 out;
  for (int i = 0; i < 3; ++i) {
    float delta = end[i] - start[i];
    if (delta > 180.0f) {
      delta -= 360.0f;
    } else if (delta < -180.0f) {
      delta += 360.0f;
    }
    out[i] = start[i] + delta * frac;
  }

  NormalizeAngles(out);
  return out;
}

float BitAngle(float angle, int num_bits) {
  if (num_bits <= 0 || num_bits >= 32) {
    return angle;
  }
  const uint32_t shift = 1u << num_bits;
  const uint32_t mask = shift - 1u;

  int d = static_cast<int>(shift * std::fmod(static_cast<double>(angle), 360.0) / 360.0);
  d &= static_cast<int>(mask);

  float result = static_cast<float>(d * (360.0 / static_cast<double>(shift)));
  if (result > 180.0f) {
    result -= 360.0f;
  } else if (result < -180.0f) {
    result += 360.0f;
  }
  return result;
}

float QuantizeCoord(float coord) {
  return static_cast<float>(static_cast<int>(coord * 32.0f)) / 32.0f;
}

Vec3 QuantizeOrigin(const Vec3& origin) {
  return {QuantizeCoord(origin.x), QuantizeCoord(origin.y), QuantizeCoord(origin.z)};
}

float QuantizeAnimTime(float time) {
  return static_cast<float>(static_cast<int32_t>(static_cast<double>(time) * 100.0) / 100.0);
}

float QuantizeAnimTimeDelta(float animtime, double sv_time) {
  if (sv_time <= 0.0 || animtime <= 0.0f) {
    return QuantizeAnimTime(animtime);
  }
  const int32_t sv_cs_double = static_cast<int32_t>(sv_time * 100.0);
  const int32_t anim_cs = static_cast<int32_t>(static_cast<double>(animtime) * 100.0);
  const int32_t delta = sv_cs_double - anim_cs;
  if (delta < 0 || delta > 255) {
    return QuantizeAnimTime(animtime);
  }
  const int32_t sv_cs_float =
      static_cast<int32_t>(static_cast<double>(static_cast<float>(sv_time)) * 100.0);
  return static_cast<float>(sv_cs_float - delta) / 100.0f;
}

}  // namespace hbf::studio
