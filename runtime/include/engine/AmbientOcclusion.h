#pragma once
#include "engine/Math.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <span>

namespace engine {

// View-space, depth-derived contact occlusion for the software renderer.
// This is screen-space visibility approximation, not bounced illumination.
struct AmbientOcclusionSettings {
    bool enabled = false;
    float radius = 0.65f; // world units
    float strength = 1.8f;
    float normalBias = 0.07f; // ignores tangent and nearly coplanar samples
    int samples = 16; // 8 (economy) or 16 (high)
    std::uint64_t maxPixels = 2'097'152; // bounded optional G-buffer allocation

    bool valid() const {
        return std::isfinite(radius) && radius > 0.0f && radius <= 10.0f &&
               std::isfinite(strength) && strength > 0.0f && strength <= 4.0f &&
               std::isfinite(normalBias) && normalBias >= 0.0f && normalBias < 0.95f &&
               (samples == 8 || samples == 16);
    }
    bool supports(int width, int height) const {
        return enabled && valid() && width >= 2 && height >= 2 &&
               width <= 8192 && height <= 8192 &&
               static_cast<std::uint64_t>(width) * height <=
                   std::min<std::uint64_t>(maxPixels, 4'194'304);
    }
};

namespace detail {
// Uses the actual renderer depth buffer (OpenGL NDC z; +infinity is background).
// Pixel coordinates follow the v0.9 rasterizer's [0,width-1] mapping, not
// half-pixel offsets. View-space normals must correspond to those same pixels.
class AmbientOcclusionSampler {
public:
    AmbientOcclusionSampler(std::span<const float> depth, int width, int height,
                            const Mat4& projection, AmbientOcclusionSettings settings)
        : depth_(depth), width_(width), height_(height), settings_(settings),
          projX_(projection.at(0,0)), projY_(projection.at(1,1)),
          a_(projection.at(2,2)), b_(projection.at(2,3)) {
        valid_ = settings_.supports(width_,height_) &&
                 depth_.size() == static_cast<std::size_t>(width_) * height_ &&
                 std::isfinite(projX_) && std::isfinite(projY_) && projX_ > 0 && projY_ > 0 &&
                 std::isfinite(a_) && std::isfinite(b_) && b_ < 0 &&
                 projection.at(3,2) == -1.0f && projection.at(3,3) == 0.0f;
        if (valid_) {
            invX_ = 1.0f / projX_;
            invY_ = 1.0f / projY_;
            stepX_ = 2.0f / static_cast<float>(width_-1);
            stepY_ = 2.0f / static_cast<float>(height_-1);
        }
    }

    bool valid() const { return valid_; }

    // Returns a fraction of ambient radiance to remove (0 means unchanged).
    // Only depth-visible geometry can occlude. Invalid/missing samples,
    // flat/tangent neighbors and neighbors outside the world radius contribute zero.
    float occlusion(int x, int y, Vec3 normal) const {
        if (!valid_ || x<0 || y<0 || x>=width_ || y>=height_) return 0.0f;
        const float nlen = normal.length();
        if (!std::isfinite(nlen) || nlen < 0.5f) return 0.0f;
        normal = normal / nlen;
        const float centerDepth = linearDepth(x,y);
        if (!(centerDepth > 0.0f)) return 0.0f;
        const auto center = position(x,y,centerDepth);
        const float radius = settings_.radius;
        const float radiusX = std::min(48.0f, radius * projX_ * 0.5f * (width_-1) / centerDepth);
        const float radiusY = std::min(48.0f, radius * projY_ * 0.5f * (height_-1) / centerDepth);
        if (radiusX < 1.5f || radiusY < 1.5f) return 0.0f;
        const float radiusSq = radius * radius;
        const float minDistanceSq = std::max(1.0e-8f, radiusSq * 1.0e-5f);

        // Fixed multi-radius kernel: 8 base taps, another 8 interleaved at
        // different angles/radii. No per-frame random noise or temporal history.
        struct Tap { float x,y; };
        constexpr std::array<Tap,16> taps{{
            { .38f, 0 },{-.38f, 0},{0,.38f},{0,-.38f},
            { .60f,.60f},{-.60f,.60f},{ .60f,-.60f},{-.60f,-.60f},
            { .27f,.27f},{-.27f,.27f},{ .27f,-.27f},{-.27f,-.27f},
            { .85f,0},{-.85f,0},{0,.85f},{0,-.85f}
        }};
        float accumulated=0.0f;
        std::array<int,16> visited{};
        int unique=0;
        for (int i=0; i<settings_.samples; ++i) {
            const int sx = x + static_cast<int>(std::round(taps[i].x * radiusX));
            const int sy = y + static_cast<int>(std::round(taps[i].y * radiusY));
            if (sx<0 || sy<0 || sx>=width_ || sy>=height_ || (sx==x && sy==y)) continue;
            const int key=sy*width_+sx;
            if (std::find(visited.begin(), visited.begin()+unique, key) != visited.begin()+unique) continue;
            visited[unique++]=key;
            const float sampleDepth=linearDepth(sx,sy);
            if (!(sampleDepth > 0.0f)) continue;
            const auto delta=position(sx,sy,sampleDepth)-center;
            const float d2=delta.dot(delta);
            if (!(d2>minDistanceSq && d2<radiusSq)) continue;
            const float d=std::sqrt(d2);
            const float above=normal.dot(delta)/d-settings_.normalBias;
            if (above<=0.0f) continue;
            const float angular=above/(1.0f-settings_.normalBias);
            const float falloff=1.0f-d/radius;
            accumulated += angular * falloff;
        }
        // Normalize by requested taps, even at screen edges and in empty
        // sky regions, to avoid artificially increasing their contribution.
        return std::clamp(settings_.strength * accumulated / settings_.samples, 0.0f, 0.85f);
    }

private:
    float linearDepth(int x, int y) const {
        const float z = depth_[static_cast<std::size_t>(y)*width_+x];
        if (!std::isfinite(z) || z < -1.001f || z > 1.001f) return 0.0f;
        const float d=b_/(z+a_);
        return std::isfinite(d) && d>0.0f ? d : 0.0f;
    }
    Vec3 position(int x, int y, float d) const {
        return {(x*stepX_-1.0f)*d*invX_,(1.0f-y*stepY_)*d*invY_,-d};
    }

    std::span<const float> depth_;
    int width_, height_;
    AmbientOcclusionSettings settings_;
    float projX_,projY_,a_,b_,invX_=0,invY_=0,stepX_=0,stepY_=0;
    bool valid_=false;
};
} // namespace detail
} // namespace engine
