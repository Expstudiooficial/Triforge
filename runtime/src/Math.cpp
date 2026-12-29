#include "engine/Math.h"
#include <algorithm>

namespace engine {

Mat4 Mat4::identity() {
    Mat4 r;
    r.m[0] = r.m[5] = r.m[10] = r.m[15] = 1.0f;
    return r;
}
Mat4 Mat4::translation(Vec3 t) {
    Mat4 r = identity();
    r.at(0, 3) = t.x; r.at(1, 3) = t.y; r.at(2, 3) = t.z;
    return r;
}
Mat4 Mat4::scaling(Vec3 s) {
    Mat4 r = identity();
    r.at(0, 0) = s.x; r.at(1, 1) = s.y; r.at(2, 2) = s.z;
    return r;
}
Mat4 Mat4::rotation(const Quaternion& qq) {
    Quaternion q = qq.normalized();
    float xx = q.x * q.x, yy = q.y * q.y, zz = q.z * q.z;
    float xy = q.x * q.y, xz = q.x * q.z, yz = q.y * q.z;
    float wx = q.w * q.x, wy = q.w * q.y, wz = q.w * q.z;
    Mat4 r = identity();
    r.at(0, 0) = 1 - 2 * (yy + zz); r.at(0, 1) = 2 * (xy - wz);     r.at(0, 2) = 2 * (xz + wy);
    r.at(1, 0) = 2 * (xy + wz);     r.at(1, 1) = 1 - 2 * (xx + zz); r.at(1, 2) = 2 * (yz - wx);
    r.at(2, 0) = 2 * (xz - wy);     r.at(2, 1) = 2 * (yz + wx);     r.at(2, 2) = 1 - 2 * (xx + yy);
    return r;
}
Mat4 Mat4::perspective(float fovY, float aspect, float n, float f) {
    // OpenGL-style clip space, camera looks down -Z, NDC z in [-1, 1].
    Mat4 r;
    float t = 1.0f / std::tan(fovY * 0.5f);
    r.at(0, 0) = t / aspect;
    r.at(1, 1) = t;
    r.at(2, 2) = (f + n) / (n - f);
    r.at(2, 3) = (2.0f * f * n) / (n - f);
    r.at(3, 2) = -1.0f;
    return r;
}
Mat4 Mat4::orthographic(float l, float r, float b, float top, float n, float f) {
    // OpenGL-style clip space, NDC z in [-1, 1].
    Mat4 m = identity();
    m.at(0, 0) = 2.0f / (r - l);
    m.at(1, 1) = 2.0f / (top - b);
    m.at(2, 2) = -2.0f / (f - n);
    m.at(0, 3) = -(r + l) / (r - l);
    m.at(1, 3) = -(top + b) / (top - b);
    m.at(2, 3) = -(f + n) / (f - n);
    return m;
}
Mat4 Mat4::lookAt(Vec3 eye, Vec3 target, Vec3 up) {
    Vec3 fwd = (target - eye).normalized();
    Vec3 right = fwd.cross(up).normalized();
    Vec3 trueUp = right.cross(fwd);
    Mat4 r = identity();
    r.at(0, 0) = right.x;  r.at(0, 1) = right.y;  r.at(0, 2) = right.z;  r.at(0, 3) = -right.dot(eye);
    r.at(1, 0) = trueUp.x; r.at(1, 1) = trueUp.y; r.at(1, 2) = trueUp.z; r.at(1, 3) = -trueUp.dot(eye);
    r.at(2, 0) = -fwd.x;   r.at(2, 1) = -fwd.y;   r.at(2, 2) = -fwd.z;   r.at(2, 3) = fwd.dot(eye);
    return r;
}
Mat4 Mat4::operator*(const Mat4& o) const {
    Mat4 r;
    for (int row = 0; row < 4; ++row)
        for (int col = 0; col < 4; ++col) {
            float sum = 0;
            for (int k = 0; k < 4; ++k) sum += at(row, k) * o.at(k, col);
            r.at(row, col) = sum;
        }
    return r;
}
Vec4 Mat4::operator*(Vec4 v) const {
    return {
        at(0,0)*v.x + at(0,1)*v.y + at(0,2)*v.z + at(0,3)*v.w,
        at(1,0)*v.x + at(1,1)*v.y + at(1,2)*v.z + at(1,3)*v.w,
        at(2,0)*v.x + at(2,1)*v.y + at(2,2)*v.z + at(2,3)*v.w,
        at(3,0)*v.x + at(3,1)*v.y + at(3,2)*v.z + at(3,3)*v.w};
}
Vec3 Mat4::transformPoint(Vec3 p) const {
    Vec4 r = (*this) * Vec4(p, 1.0f);
    if (r.w != 0 && r.w != 1) return {r.x / r.w, r.y / r.w, r.z / r.w};
    return {r.x, r.y, r.z};
}
Vec3 Mat4::transformDirection(Vec3 d) const {
    Vec4 r = (*this) * Vec4(d, 0.0f);
    return {r.x, r.y, r.z};
}
Mat4 Mat4::transposed() const {
    Mat4 r;
    for (int i = 0; i < 4; ++i)
        for (int j = 0; j < 4; ++j) r.at(i, j) = at(j, i);
    return r;
}
Mat4 Mat4::inverse() const {
    // Gauss-Jordan with partial pivoting on an augmented matrix.
    float a[4][8] = {};
    for (int i = 0; i < 4; ++i) {
        for (int j = 0; j < 4; ++j) a[i][j] = at(i, j);
        a[i][4 + i] = 1.0f;
    }
    for (int col = 0; col < 4; ++col) {
        int pivot = col;
        for (int row = col + 1; row < 4; ++row)
            if (std::fabs(a[row][col]) > std::fabs(a[pivot][col])) pivot = row;
        if (std::fabs(a[pivot][col]) < 1e-12f) return identity();
        if (pivot != col)
            for (int j = 0; j < 8; ++j) std::swap(a[col][j], a[pivot][j]);
        float div = a[col][col];
        for (int j = 0; j < 8; ++j) a[col][j] /= div;
        for (int row = 0; row < 4; ++row) {
            if (row == col) continue;
            float factor = a[row][col];
            for (int j = 0; j < 8; ++j) a[row][j] -= factor * a[col][j];
        }
    }
    Mat4 r;
    for (int i = 0; i < 4; ++i)
        for (int j = 0; j < 4; ++j) r.at(i, j) = a[i][4 + j];
    return r;
}

} // namespace engine
