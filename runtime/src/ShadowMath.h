#pragma once
// Internal helpers shared by the software and GL shadow passes so both
// renderers frame the directional shadow map identically.
#include "engine/Scene.h"
#include <algorithm>
#include <cmath>

namespace engine::detail {

// Scene bounds (center + radius) over all mesh vertices in world space.
inline void sceneBounds(const Scene& scene, Vec3& center, float& radius) {
    Vec3 mn{1e30f, 1e30f, 1e30f}, mx{-1e30f, -1e30f, -1e30f};
    bool any = false;
    scene.registry().each<MeshRenderer>([&](Entity e, const MeshRenderer& mr) {
        const Mesh* mesh = scene.mesh(mr.meshId);
        if (!mesh) return;
        Mat4 world = scene.worldMatrix(e);
        for (const Vertex& v : mesh->vertices) {
            Vec3 p = world.transformPoint(v.position);
            mn = {std::min(mn.x, p.x), std::min(mn.y, p.y), std::min(mn.z, p.z)};
            mx = {std::max(mx.x, p.x), std::max(mx.y, p.y), std::max(mx.z, p.z)};
            any = true;
        }
    });
    if (!any) { center = {}; radius = 5.0f; return; }
    center = (mn + mx) * 0.5f;
    radius = std::max(2.0f, (mx - mn).length() * 0.5f);
}

// Shadow framing bounds: scene bounds with radius capped. A huge ground
// plane (e.g. contract sample scaled 14x) would otherwise make shadow
// texels metres wide and every lit face acne. Outside the capped frustum
// receivers are treated as lit (documented limitation).
inline void shadowBounds(const Scene& scene, Vec3& center, float& radius) {
    sceneBounds(scene, center, radius);
    radius = std::min(radius, 15.0f);
}

// Orthographic light view-projection framing the scene bounds.
inline Mat4 shadowViewProj(Vec3 center, float radius, Vec3 towardLight) {
    Vec3 up = std::fabs(towardLight.y) > 0.9f ? Vec3{0, 0, 1} : Vec3{0, 1, 0};
    Mat4 view = Mat4::lookAt(center + towardLight * (radius * 2.0f), center, up);
    Mat4 proj = Mat4::orthographic(-radius, radius, -radius, radius, 0.1f,
                                   radius * 4.0f);
    return proj * view;
}

// Slope-scaled shadow bias (v0.6 acne fix). A fixed bias is too small
// for faces at grazing angles to the light (depth changes fast across a
// shadow texel there -> self-shadow stripes/acne) and too large for
// faces facing the light (peter-panning). Both renderers use these exact
// formulas: normal offset grows as NdotL drops, depth bias grows with
// the depth slope tan(theta) = sqrt(1-NdotL^2)/NdotL.
inline float shadowTexelWorldSize(float radius, int size) {
    return 2.0f * radius / static_cast<float>(std::max(size, 1));
}
// Base normal offset in world units (~1.5 shadow texels).
inline float shadowNormalBias(float radius, int size) {
    return std::max(0.01f, shadowTexelWorldSize(radius, size) * 1.25f);
}
inline float shadowNormalBiasFor(float baseBias, float nDotL) {
    float c = std::clamp(nDotL, 0.0f, 1.0f);
    return baseBias * (0.5f + (1.0f - c));
}
// Depth bias in depth01 units, physically scaled: one shadow texel of
// lateral offset changes depth by texelWorld*slope along the light;
// divide by the ortho depth range (~4*radius) to get depth01. An
// unscaled constant either acnes (small frustum) or erases shadows
// (large frustum). GLSL mirrors this with uShadowDepthBiasScale =
// texelWorld/depthRange and db = scale * (0.35 + 0.65*min(slope, 4)).
inline float shadowDepthBiasScale(float radius, int size) {
    return shadowTexelWorldSize(radius, size) / std::max(4.0f * radius, 1e-3f);
}
inline float shadowDepthBiasFor(float nDotL, float radius, int size) {
    float c = std::clamp(nDotL, 0.05f, 1.0f);
    float slope = std::sqrt(std::max(0.0f, 1.0f - c * c)) / c;
    return shadowDepthBiasScale(radius, size) * (0.35f + 0.65f * std::min(slope, 4.0f));
}
constexpr float kShadowDepthBias = 0.0015f; // legacy reference value

} // namespace engine::detail
