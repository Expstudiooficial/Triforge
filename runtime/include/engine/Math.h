#pragma once
#include <cmath>

namespace engine {

constexpr float kPi = 3.14159265358979323846f;
inline float radians(float deg) { return deg * kPi / 180.0f; }
inline float clampf(float v, float lo, float hi) { return v < lo ? lo : (v > hi ? hi : v); }

struct Vec2 {
    float x = 0, y = 0;
    Vec2() = default;
    Vec2(float x_, float y_) : x(x_), y(y_) {}
    Vec2 operator+(Vec2 o) const { return {x + o.x, y + o.y}; }
    Vec2 operator-(Vec2 o) const { return {x - o.x, y - o.y}; }
    Vec2 operator*(float s) const { return {x * s, y * s}; }
    float dot(Vec2 o) const { return x * o.x + y * o.y; }
    float length() const { return std::sqrt(dot(*this)); }
    Vec2 normalized() const { float l = length(); return l > 0 ? (*this) * (1.0f / l) : Vec2{}; }
};

struct Vec3 {
    float x = 0, y = 0, z = 0;
    Vec3() = default;
    Vec3(float x_, float y_, float z_) : x(x_), y(y_), z(z_) {}
    Vec3 operator+(Vec3 o) const { return {x + o.x, y + o.y, z + o.z}; }
    Vec3 operator-(Vec3 o) const { return {x - o.x, y - o.y, z - o.z}; }
    Vec3 operator-() const { return {-x, -y, -z}; }
    Vec3 operator*(float s) const { return {x * s, y * s, z * s}; }
    Vec3 operator/(float s) const { return {x / s, y / s, z / s}; }
    Vec3& operator+=(Vec3 o) { x += o.x; y += o.y; z += o.z; return *this; }
    float dot(Vec3 o) const { return x * o.x + y * o.y + z * o.z; }
    Vec3 cross(Vec3 o) const {
        return {y * o.z - z * o.y, z * o.x - x * o.z, x * o.y - y * o.x};
    }
    float length() const { return std::sqrt(dot(*this)); }
    Vec3 normalized() const { float l = length(); return l > 0 ? (*this) / l : Vec3{}; }
    // Component-wise multiply (colors).
    Vec3 hadamard(Vec3 o) const { return {x * o.x, y * o.y, z * o.z}; }
};
inline Vec3 operator*(float s, Vec3 v) { return v * s; }

struct Vec4 {
    float x = 0, y = 0, z = 0, w = 0;
    Vec4() = default;
    Vec4(float x_, float y_, float z_, float w_) : x(x_), y(y_), z(z_), w(w_) {}
    Vec4(Vec3 v, float w_) : x(v.x), y(v.y), z(v.z), w(w_) {}
    float dot(Vec4 o) const { return x * o.x + y * o.y + z * o.z + w * o.w; }
};

struct Quaternion {
    float w = 1, x = 0, y = 0, z = 0;
    static Quaternion identity() { return {}; }
    static Quaternion axisAngle(Vec3 axis, float angleRad) {
        Vec3 a = axis.normalized();
        float s = std::sin(angleRad * 0.5f);
        return {std::cos(angleRad * 0.5f), a.x * s, a.y * s, a.z * s};
    }
    Quaternion operator*(const Quaternion& o) const {
        return {
            w * o.w - x * o.x - y * o.y - z * o.z,
            w * o.x + x * o.w + y * o.z - z * o.y,
            w * o.y - x * o.z + y * o.w + z * o.x,
            w * o.z + x * o.y - y * o.x + z * o.w};
    }
    Quaternion normalized() const {
        float l = std::sqrt(w * w + x * x + y * y + z * z);
        return l > 0 ? Quaternion{w / l, x / l, y / l, z / l} : identity();
    }
    Vec3 rotate(Vec3 v) const {
        Vec3 q{x, y, z};
        Vec3 t = q.cross(v) * 2.0f;
        return v + t * w + q.cross(t);
    }
};

// Row-major 4x4 matrix. Transforms column vectors: result = M * v.
// Composition A * B applies B first, then A.
struct Mat4 {
    float m[16] = {};
    static Mat4 identity();
    static Mat4 translation(Vec3 t);
    static Mat4 scaling(Vec3 s);
    static Mat4 rotation(const Quaternion& q);
    static Mat4 perspective(float fovYRadians, float aspect, float nearPlane, float farPlane);
    static Mat4 orthographic(float left, float right, float bottom, float top,
                             float nearPlane, float farPlane);
    static Mat4 lookAt(Vec3 eye, Vec3 target, Vec3 up);

    float& at(int row, int col) { return m[row * 4 + col]; }
    float at(int row, int col) const { return m[row * 4 + col]; }

    Mat4 operator*(const Mat4& o) const;
    Vec4 operator*(Vec4 v) const;
    Vec3 transformPoint(Vec3 p) const;   // w=1, perspective divide if needed
    Vec3 transformDirection(Vec3 d) const; // w=0
    Mat4 transposed() const;
    Mat4 inverse() const; // general inverse; identity if singular
};

} // namespace engine
