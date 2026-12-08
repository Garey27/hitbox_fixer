#ifndef HBF_STUDIO_MATH_H_
#define HBF_STUDIO_MATH_H_

#include <cmath>
#include <cstdint>

namespace hbf::studio {

constexpr double kPi = 3.14159265358979323846;
constexpr double kDegToRad = kPi / 180.0;
constexpr double kRadToDeg = 180.0 / kPi;

constexpr int kPitch = 0;
constexpr int kYaw = 1;
constexpr int kRoll = 2;

struct Vec3 {
  float x = 0.0f;
  float y = 0.0f;
  float z = 0.0f;

  float& operator[](int i) { return (i == 0) ? x : ((i == 1) ? y : z); }
  float operator[](int i) const { return (i == 0) ? x : ((i == 1) ? y : z); }

  Vec3 operator+(const Vec3& rhs) const { return {x + rhs.x, y + rhs.y, z + rhs.z}; }
  Vec3 operator-(const Vec3& rhs) const { return {x - rhs.x, y - rhs.y, z - rhs.z}; }
  Vec3 operator*(float s) const { return {x * s, y * s, z * s}; }

  float Length() const { return std::sqrt(x * x + y * y + z * z); }
  float LengthSquared() const { return x * x + y * y + z * z; }
  float Length2DSquared() const { return x * x + y * y; }
};

struct Vec4 {
  float x = 0.0f;
  float y = 0.0f;
  float z = 0.0f;
  float w = 0.0f;

  float& operator[](int i) { return (i == 0) ? x : ((i == 1) ? y : ((i == 2) ? z : w)); }
  float operator[](int i) const { return (i == 0) ? x : ((i == 1) ? y : ((i == 2) ? z : w)); }
};

using Matrix3x4 = float[3][4];

inline bool VectorCompare(const float* v1, const float* v2) {
  return v1[0] == v2[0] && v1[1] == v2[1] && v1[2] == v2[2];
}

inline bool VectorCompare(const Vec3& v1, const Vec3& v2) {
  return v1.x == v2.x && v1.y == v2.y && v1.z == v2.z;
}

inline Vec3 VectorMA(const Vec3& start, float scale, const Vec3& dir) {
  return {start.x + scale * dir.x, start.y + scale * dir.y, start.z + scale * dir.z};
}

void AngleMatrix(const Vec3& angles, Matrix3x4 out);
void AngleQuaternion(const float* angles, float* quaternion);
void QuaternionSlerp(const float* p, float* q, float t, float* qt);
void QuaternionMatrix(const float* quaternion, Matrix3x4 out);
void ConcatTransforms(const Matrix3x4 in1, const Matrix3x4 in2, Matrix3x4 out);
Vec3 VectorTransform(const Vec3& in, const Matrix3x4 matrix);

void NormalizeAngles(Vec3& angles);
void SanitizeViewAngles(Vec3& view_angles);
Vec3 InterpolateAngles(Vec3 start, Vec3 end, float frac);

// Network delta quantization helpers.
float BitAngle(float angle, int num_bits);
float QuantizeCoord(float coord);
Vec3 QuantizeOrigin(const Vec3& origin);
float QuantizeAnimTime(float time);
float QuantizeAnimTimeDelta(float animtime, double sv_time);

}  // namespace hbf::studio

#endif  // HBF_STUDIO_MATH_H_
