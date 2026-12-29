#include "engine/Renderer.h"
#include "engine/Particles.h"
#include "ShadowMath.h"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <limits>
#include <new>
#include <unordered_map>

namespace engine {

bool Image::savePPM(const std::string& path) const {
    std::FILE* f = std::fopen(path.c_str(), "wb");
    if (!f) return false;
    std::fprintf(f, "P6\n%d %d\n255\n", width, height);
    for (Vec3 p : pixels) {
        unsigned char rgb[3] = {
            static_cast<unsigned char>(clampf(p.x, 0, 1) * 255.0f + 0.5f),
            static_cast<unsigned char>(clampf(p.y, 0, 1) * 255.0f + 0.5f),
            static_cast<unsigned char>(clampf(p.z, 0, 1) * 255.0f + 0.5f)};
        std::fwrite(rgb, 1, 3, f);
    }
    std::fclose(f);
    return true;
}

namespace {
float smoothstep01(float x) {
    x = clampf(x, 0.0f, 1.0f);
    return x * x * (3.0f - 2.0f * x);
}
} // namespace

Vec3 skyRadiance(Vec3 dir, Vec3 sunDir, Vec3 sunColor) {
    Vec3 d = dir.normalized();
    float y = d.y;
    Vec3 zenith{0.03f, 0.12f, 0.50f};
    Vec3 horizon{0.55f, 0.68f, 0.88f};
    Vec3 ground{0.23f, 0.20f, 0.16f};
    Vec3 sky;
    if (y >= 0.0f) {
        float t = std::pow(1.0f - y, 3.0f); // haze concentrated at horizon
        sky = zenith * (1.0f - t) + horizon * t;
    } else {
        float t = std::pow(std::min(-y * 3.0f, 1.0f), 0.7f);
        sky = horizon * (1.0f - t) + ground * t;
    }
    float cosSun = std::max(d.dot(sunDir.normalized()), 0.0f);
    // Sun disc (smooth edge, HDR so tone mapping blooms it white) + glow.
    float disc = smoothstep01((cosSun - 0.9993f) / 0.0006f);
    float glow = std::pow(cosSun, 180.0f) * 0.55f + std::pow(cosSun, 8.0f) * 0.08f;
    sky += sunColor * (disc * 9.0f + glow);
    return sky;
}

Aabb meshLocalBounds(const Mesh& mesh) {
    Aabb bounds;
    if (mesh.vertices.empty()) return bounds;
    Vec3 mn = mesh.vertices[0].position;
    Vec3 mx = mn;
    for (const Vertex& v : mesh.vertices) {
        mn = {std::min(mn.x, v.position.x), std::min(mn.y, v.position.y),
              std::min(mn.z, v.position.z)};
        mx = {std::max(mx.x, v.position.x), std::max(mx.y, v.position.y),
              std::max(mx.z, v.position.z)};
    }
    bounds.min = mn;
    bounds.max = mx;
    bounds.valid = true;
    return bounds;
}

Aabb transformAabb(const Aabb& bounds, const Mat4& world) {
    if (!bounds.valid) return bounds;
    Aabb out;
    for (int i = 0; i < 8; ++i) {
        Vec3 corner{i & 1 ? bounds.max.x : bounds.min.x,
                    i & 2 ? bounds.max.y : bounds.min.y,
                    i & 4 ? bounds.max.z : bounds.min.z};
        Vec3 p = world.transformPoint(corner);
        if (i == 0) {
            out.min = out.max = p;
        } else {
            out.min = {std::min(out.min.x, p.x), std::min(out.min.y, p.y),
                       std::min(out.min.z, p.z)};
            out.max = {std::max(out.max.x, p.x), std::max(out.max.y, p.y),
                       std::max(out.max.z, p.z)};
        }
    }
    out.valid = true;
    return out;
}

Frustum Frustum::fromViewProjection(const Mat4& vp) {
    // Clip space: -w <= x,y,z <= w. Each plane is row3 +/- row_i of the
    // row-major view-projection, normalized so d is a world distance.
    Frustum frustum;
    const int signs[6][2] = {{0, 1}, {0, -1}, {1, 1}, {1, -1}, {2, 1}, {2, -1}};
    for (int i = 0; i < 6; ++i) {
        int row = signs[i][0];
        float s = static_cast<float>(signs[i][1]);
        Vec3 n{vp.at(3, 0) + s * vp.at(row, 0), vp.at(3, 1) + s * vp.at(row, 1),
               vp.at(3, 2) + s * vp.at(row, 2)};
        float d = vp.at(3, 3) + s * vp.at(row, 3);
        float len = n.length();
        if (len > 0) {
            n = n / len;
            d /= len;
        }
        frustum.planes[i] = {n, d};
    }
    return frustum;
}

bool Frustum::intersects(const Aabb& bounds) const {
    if (!bounds.valid) return true;
    for (const Plane& plane : planes) {
        // P-vertex: the corner farthest along the plane normal. If even
        // it is outside, the whole box is outside this plane.
        Vec3 p{plane.normal.x >= 0 ? bounds.max.x : bounds.min.x,
               plane.normal.y >= 0 ? bounds.max.y : bounds.min.y,
               plane.normal.z >= 0 ? bounds.max.z : bounds.min.z};
        if (plane.normal.dot(p) + plane.d < -1e-4f) return false;
    }
    return true;
}

namespace detail {
int selectRenderMeshId(const Scene& scene, const MeshRenderer& mr, Vec3 cameraPos,
                       Vec3 entityWorldPos, float lodDistanceScale) {
    if (mr.lodMeshId < 0 || mr.lodDistance <= 0.0f) return mr.meshId;
    const Mesh* lod = scene.mesh(mr.lodMeshId);
    if (!lod || lod->vertices.empty() || lod->indices.empty()) return mr.meshId;
    float scale = lodDistanceScale > 0.0f ? lodDistanceScale : 1.0f;
    float dist = (entityWorldPos - cameraPos).length();
    return dist > mr.lodDistance * scale ? mr.lodMeshId : mr.meshId;
}
} // namespace detail

Vec3 hemisphereAmbient(Vec3 normal) {
    float t = 0.5f + 0.5f * clampf(normal.y, -1.0f, 1.0f);
    Vec3 skyAmb{0.15f, 0.17f, 0.20f};
    Vec3 groundAmb{0.08f, 0.07f, 0.06f};
    return groundAmb * (1.0f - t) + skyAmb * t;
}

namespace {
struct ClipVertex {
    Vec4 clip;
    Vec3 worldPos;
    Vec3 worldNormal;
    Vec2 uv;
    Vec3 color{1, 1, 1};
};
float edge(Vec2 a, Vec2 b, Vec2 p) {
    return (p.x - a.x) * (b.y - a.y) - (p.y - a.y) * (b.x - a.x);
}

// ---- Shading (mirrored in GlRenderer GLSL) --------------------------------
Vec3 acesToneMap(Vec3 c, float exposure) {
    auto curve = [](float x) {
        x = std::max(x, 0.0f);
        return clampf((x * (2.51f * x + 0.03f)) / (x * (2.43f * x + 0.59f) + 0.14f),
                      0.0f, 1.0f);
    };
    Vec3 mapped{curve(c.x * exposure), curve(c.y * exposure), curve(c.z * exposure)};
    const float invGamma = 1.0f / 2.2f;
    return {std::pow(mapped.x, invGamma), std::pow(mapped.y, invGamma),
            std::pow(mapped.z, invGamma)};
}

// Cook-Torrance GGX direct-light BRDF * NdotL (pi folded into light
// intensity, the common real-time simplification). L points toward light.
Vec3 pbrDirect(Vec3 albedo, float roughness, float metallic, Vec3 n, Vec3 v,
               Vec3 l, Vec3 radiance) {
    float nDotL = std::max(n.dot(l), 0.0f);
    if (nDotL <= 0.0f) return {};
    float nDotV = std::max(n.dot(v), 0.0f);
    Vec3 h = (v + l).normalized();
    float nDotH = std::max(n.dot(h), 0.0f);
    float vDotH = std::max(v.dot(h), 0.0f);
    float rough = clampf(roughness, 0.04f, 1.0f);
    float alpha = rough * rough;
    float alpha2 = alpha * alpha;
    float denomD = nDotH * nDotH * (alpha2 - 1.0f) + 1.0f;
    float distribution = alpha2 / std::max(3.14159265f * denomD * denomD, 1e-6f);
    float k = (rough + 1.0f) * (rough + 1.0f) / 8.0f;
    auto geometry = [k](float nDotX) { return nDotX / (nDotX * (1.0f - k) + k); };
    float geometryTerm = geometry(nDotV) * geometry(nDotL);
    Vec3 f0 = Vec3{0.04f, 0.04f, 0.04f} * (1.0f - metallic) + albedo * metallic;
    float f5 = 1.0f - vDotH; float fresnelPow = f5 * f5 * f5 * f5 * f5;
    Vec3 fresnel = f0 + (Vec3{1, 1, 1} - f0) * fresnelPow;
    Vec3 specular = fresnel * (distribution * geometryTerm /
                               std::max(4.0f * nDotV * nDotL, 1e-4f));
    Vec3 diffuse = albedo * (1.0f - metallic);
    return (diffuse + specular * 3.14159265f).hadamard(radiance) * nDotL;
}

// ---- Post-processing (mirrored in GlRenderer GLSL) -------------------------
float luminance(Vec3 c) { return c.x * 0.2126f + c.y * 0.7152f + c.z * 0.0722f; }

// Bright pass with a soft knee below the threshold (the common
// quadratic soft-threshold curve): pixels well above the threshold pass
// through scaled by their excess, pixels near it fade in smoothly.
Vec3 bloomBrightPass(Vec3 c, float threshold) {
    float lum = luminance(c);
    float knee = std::max(threshold * 0.5f, 1e-4f);
    float soft = clampf(lum - threshold + knee, 0.0f, 2.0f * knee);
    soft = soft * soft / (4.0f * knee);
    float contrib = std::max(soft, lum - threshold) / std::max(lum, 1e-5f);
    return c * contrib;
}

// One separable 9-tap Gaussian blur pass over a w x h buffer. stepX/stepY
// select the axis (one is 0). Edge texels clamp, matching GL clamp-to-edge.
void blurPass(const std::vector<Vec3>& src, std::vector<Vec3>& dst, int w,
              int h, int stepX, int stepY) {
    static constexpr float kWeights[5] = {0.227027f, 0.1945946f, 0.1216216f,
                                          0.054054f, 0.016216f};
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            auto sample = [&](int sx, int sy) {
                sx = std::min(std::max(sx, 0), w - 1);
                sy = std::min(std::max(sy, 0), h - 1);
                return src[static_cast<std::size_t>(sy) * w + sx];
            };
            Vec3 sum = sample(x, y) * kWeights[0];
            for (int i = 1; i < 5; ++i) {
                sum += sample(x + stepX * i, y + stepY * i) * kWeights[i];
                sum += sample(x - stepX * i, y - stepY * i) * kWeights[i];
            }
            dst[static_cast<std::size_t>(y) * w + x] = sum;
        }
    }
}

// Bilinear sample of a w x h buffer at normalized uv (clamp-to-edge),
// matching GL linear filtering of the bloom texture in the composite.
Vec3 sampleBilinear(const std::vector<Vec3>& buf, int w, int h, float u,
                    float v) {
    float fx = clampf(u, 0.0f, 1.0f) * w - 0.5f;
    float fy = clampf(v, 0.0f, 1.0f) * h - 0.5f;
    int x0 = static_cast<int>(std::floor(fx));
    int y0 = static_cast<int>(std::floor(fy));
    float tx = fx - static_cast<float>(x0);
    float ty = fy - static_cast<float>(y0);
    auto texel = [&](int x, int y) {
        x = std::min(std::max(x, 0), w - 1);
        y = std::min(std::max(y, 0), h - 1);
        return buf[static_cast<std::size_t>(y) * w + x];
    };
    Vec3 top = texel(x0, y0) * (1.0f - tx) + texel(x0 + 1, y0) * tx;
    Vec3 bottom = texel(x0, y0 + 1) * (1.0f - tx) + texel(x0 + 1, y0 + 1) * tx;
    return top * (1.0f - ty) + bottom * ty;
}

// Full post chain, in place: `img` enters as linear HDR (sky + meshes,
// tone mapping/clamping deferred) and leaves as display-space [0,1].
// Order: bloom composite (linear) -> ACES if PBR -> saturation/contrast
// grading -> vignette -> clamp -> FXAA. Mirrors the GL composite shader.
void applyPostProcessing(Image& img, const RenderSettings& settings, bool pbr) {
    const int width = img.width;
    const int height = img.height;
    if (width <= 0 || height <= 0) return;

    // Bloom: bright pass at half resolution (2x2 box downsample, like GL
    // linear filtering into the half-res target), then 4 rounds of
    // separable blur ping-ponging between two half-res buffers.
    std::vector<Vec3> bloom;
    int bloomW = 0, bloomH = 0;
    const float bloomIntensity = std::max(settings.bloomIntensity, 0.0f);
    if (settings.bloom && bloomIntensity > 0.0f) {
        bloomW = std::max(1, (width + 1) / 2);
        bloomH = std::max(1, (height + 1) / 2);
        const float threshold = std::max(settings.bloomThreshold, 0.0f);
        std::vector<Vec3> ping(static_cast<std::size_t>(bloomW) * bloomH);
        std::vector<Vec3> pong(ping.size());
        for (int y = 0; y < bloomH; ++y) {
            for (int x = 0; x < bloomW; ++x) {
                Vec3 sum{};
                int count = 0;
                for (int dy = 0; dy < 2; ++dy) {
                    for (int dx = 0; dx < 2; ++dx) {
                        int sx = std::min(x * 2 + dx, width - 1);
                        int sy = std::min(y * 2 + dy, height - 1);
                        sum += img.at(sx, sy);
                        ++count;
                    }
                }
                ping[static_cast<std::size_t>(y) * bloomW + x] =
                    bloomBrightPass(sum / static_cast<float>(count), threshold);
            }
        }
        for (int i = 0; i < 4; ++i) {
            blurPass(ping, pong, bloomW, bloomH, 1, 0);
            blurPass(pong, ping, bloomW, bloomH, 0, 1);
        }
        bloom = std::move(ping);
    }

    const float saturation = std::max(settings.saturation, 0.0f);
    const float contrast = std::max(settings.contrast, 0.0f);
    const float vignette = clampf(settings.vignette, 0.0f, 1.0f);
    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x) {
            Vec3 c = img.at(x, y);
            if (!bloom.empty()) {
                float u = (x + 0.5f) / static_cast<float>(width);
                float v = (y + 0.5f) / static_cast<float>(height);
                c += sampleBilinear(bloom, bloomW, bloomH, u, v) *
                     bloomIntensity;
            }
            if (pbr) c = acesToneMap(c, settings.exposure);
            float lum = luminance(c);
            c = Vec3{lum, lum, lum} * (1.0f - saturation) + c * saturation;
            c = (c - Vec3{0.5f, 0.5f, 0.5f}) * contrast +
                Vec3{0.5f, 0.5f, 0.5f};
            if (vignette > 0.0f) {
                float nx = (x + 0.5f) / static_cast<float>(width) * 2.0f - 1.0f;
                float ny = (y + 0.5f) / static_cast<float>(height) * 2.0f - 1.0f;
                float r2 = (nx * nx + ny * ny) * 0.5f; // 0 center, 1 corners
                float t = clampf((r2 - 0.25f) / 0.75f, 0.0f, 1.0f);
                float falloff = t * t * (3.0f - 2.0f * t);
                c = c * (1.0f - vignette * falloff);
            }
            img.at(x, y) = {clampf(c.x, 0.0f, 1.0f), clampf(c.y, 0.0f, 1.0f),
                            clampf(c.z, 0.0f, 1.0f)};
        }
    }

    // Simple FXAA: where the luminance range across the 4-neighborhood
    // is significant, blend toward the neighbor pair across the edge
    // (vertical pair for a horizontal edge and vice versa). Flat areas
    // are untouched. Reads from a copy so blends don't cascade.
    if (settings.fxaa) {
        std::vector<Vec3> src = img.pixels;
        auto at = [&](int x, int y) {
            x = std::min(std::max(x, 0), width - 1);
            y = std::min(std::max(y, 0), height - 1);
            return src[static_cast<std::size_t>(y) * width + x];
        };
        for (int y = 0; y < height; ++y) {
            for (int x = 0; x < width; ++x) {
                Vec3 center = at(x, y);
                Vec3 n = at(x, y - 1), s = at(x, y + 1);
                Vec3 e = at(x + 1, y), w = at(x - 1, y);
                float lC = luminance(center);
                float lN = luminance(n), lS = luminance(s);
                float lE = luminance(e), lW = luminance(w);
                float range = std::max({lC, lN, lS, lE, lW}) -
                              std::min({lC, lN, lS, lE, lW});
                if (range <= 0.08f) continue;
                Vec3 across = std::fabs(lN - lS) > std::fabs(lE - lW)
                                  ? (n + s) * 0.5f
                                  : (e + w) * 0.5f;
                float amount = std::min(0.5f, (range - 0.08f) * 1.5f);
                img.at(x, y) = center * (1.0f - amount) + across * amount;
            }
        }
    }
}

// ---- Directional shadow map (CPU) -----------------------------------------
struct ShadowMap {
    int size = 0;
    std::vector<float> depth; // depth01, row 0 = top of light frustum
    Mat4 lightViewProj = Mat4::identity();
    float normalBias = 0.03f;
    float radius = 5.0f;
    bool valid = false;

    // 1 = fully lit, 0 = fully shadowed. 3x3 PCF, slope-scaled bias.
    float sample(Vec3 worldPos, Vec3 normal, Vec3 towardLight) const {
        if (!valid) return 1.0f;
        float nDotL = normal.dot(towardLight);
        float nb = detail::shadowNormalBiasFor(normalBias, nDotL);
        float db = detail::shadowDepthBiasFor(nDotL, radius, size);
        Vec4 clip = lightViewProj * Vec4(worldPos + normal * nb, 1.0f);
        Vec3 ndc{clip.x / clip.w, clip.y / clip.w, clip.z / clip.w};
        if (ndc.x < -1 || ndc.x > 1 || ndc.y < -1 || ndc.y > 1 || ndc.z > 1)
            return 1.0f;
        float u = ndc.x * 0.5f + 0.5f;
        float v = 0.5f - ndc.y * 0.5f; // row 0 = top
        float currentDepth = ndc.z * 0.5f + 0.5f;
        float texel = 1.0f / static_cast<float>(size);
        float lit = 0.0f;
        for (int dy = -1; dy <= 1; ++dy) {
            for (int dx = -1; dx <= 1; ++dx) {
                float su = clampf(u + dx * texel, 0.0f, 1.0f);
                float sv = clampf(v + dy * texel, 0.0f, 1.0f);
                int tx = std::min(size - 1, static_cast<int>(su * size));
                int ty = std::min(size - 1, static_cast<int>(sv * size));
                float stored = depth[static_cast<std::size_t>(ty) * size + tx];
                lit += (currentDepth - db <= stored) ? 1.0f : 0.0f;
            }
        }
        return lit / 9.0f;
    }
};

ShadowMap renderShadowMap(const Scene& scene, Vec3 towardLight, int size) {
    ShadowMap sm;
    sm.size = std::max(64, size);
    sm.depth.assign(static_cast<std::size_t>(sm.size) * sm.size, 1.0f);
    Vec3 center;
    float radius;
    detail::shadowBounds(scene, center, radius);
    sm.lightViewProj = detail::shadowViewProj(center, radius, towardLight);
    sm.normalBias = detail::shadowNormalBias(radius, sm.size);
    sm.radius = radius;
    sm.valid = true;

    scene.registry().each<MeshRenderer>([&](Entity e, const MeshRenderer& mr) {
        const Mesh* mesh = scene.mesh(mr.meshId);
        if (!mesh) return;
        Mat4 mvp = sm.lightViewProj * scene.worldMatrix(e);
        for (std::size_t i = 0; i + 2 < mesh->indices.size(); i += 3) {
            Vec2 screen[3];
            float depth01[3];
            for (int k = 0; k < 3; ++k) {
                Vec4 clip = mvp * Vec4(mesh->vertices[mesh->indices[i + k]].position, 1.0f);
                float invW = clip.w != 0 ? 1.0f / clip.w : 1.0f;
                screen[k] = {(clip.x * invW * 0.5f + 0.5f) * (sm.size - 1),
                             (0.5f - clip.y * invW * 0.5f) * (sm.size - 1)};
                depth01[k] = clip.z * invW * 0.5f + 0.5f;
            }
            float area = edge(screen[0], screen[1], screen[2]);
            if (std::fabs(area) < 1e-9f) continue;
            int minX = std::max(0, static_cast<int>(std::floor(
                std::min({screen[0].x, screen[1].x, screen[2].x}))));
            int maxX = std::min(sm.size - 1, static_cast<int>(std::ceil(
                std::max({screen[0].x, screen[1].x, screen[2].x}))));
            int minY = std::max(0, static_cast<int>(std::floor(
                std::min({screen[0].y, screen[1].y, screen[2].y}))));
            int maxY = std::min(sm.size - 1, static_cast<int>(std::ceil(
                std::max({screen[0].y, screen[1].y, screen[2].y}))));
            float dw0dx = (screen[2].y - screen[1].y) / area;
            float dw1dx = (screen[0].y - screen[2].y) / area;
            float dw2dx = (screen[1].y - screen[0].y) / area;
            for (int y = minY; y <= maxY; ++y) {
                Vec2 rowStart{static_cast<float>(minX), static_cast<float>(y)};
                float w0 = edge(screen[1], screen[2], rowStart) / area;
                float w1 = edge(screen[2], screen[0], rowStart) / area;
                float w2 = edge(screen[0], screen[1], rowStart) / area;
                for (int x = minX; x <= maxX; ++x, w0 += dw0dx, w1 += dw1dx,
                     w2 += dw2dx) {
                    if (w0 < 0 || w1 < 0 || w2 < 0) continue;
                    float d = w0 * depth01[0] + w1 * depth01[1] + w2 * depth01[2];
                    float& stored = sm.depth[static_cast<std::size_t>(y) * sm.size + x];
                    if (d < stored) stored = d;
                }
            }
        }
    });
    return sm;
}
} // namespace

Image SoftwareRenderer::render(const Scene& scene, Entity cameraEntity,
                               int width, int height, RenderStats* stats,
                               const RenderSettings& settings) const {
    auto start = std::chrono::steady_clock::now();
    Image img(width, height);
    std::vector<float> depth(static_cast<std::size_t>(width) * height,
                             std::numeric_limits<float>::infinity());
    const bool pbr = settings.shading == ShadingModel::Pbr;
    // Post on: `img` is a linear HDR buffer until applyPostProcessing
    // runs after the opaque pass (tone mapping/clamping deferred).
    // Post off: the exact pre-post direct path, byte-identical output.
    const bool post = settings.postEnabled();
    bool aoEnabled = pbr && settings.ambientOcclusion.supports(width,height);
    // AO needs linear ambient radiance and final frontmost normals. Only
    // allocate these two buffers when explicitly enabled and within budget.
    std::vector<Vec3> aoNormal, aoAmbient;
    if (aoEnabled) {
        try {
            aoNormal.resize(depth.size());
            aoAmbient.resize(depth.size());
        } catch (const std::bad_alloc&) {
            // Failure to allocate optional buffers falls back to the exact
            // non-AO path; ambientOcclusionApplied remains false.
            std::vector<Vec3>().swap(aoNormal);
            std::vector<Vec3>().swap(aoAmbient);
            aoEnabled=false;
        }
    }
    const bool deferTone = post || aoEnabled;

    const Registry& reg = scene.registry();
    const Camera* cam = reg.get<Camera>(cameraEntity);
    const Transform* camT = reg.get<Transform>(cameraEntity);
    Camera fallbackCam;
    Vec3 eye{0, 2, 6};
    if (camT) eye = scene.worldMatrix(cameraEntity).transformPoint(Vec3{});
    const Camera& camera = cam ? *cam : fallbackCam;
    float aspect = height > 0 ? static_cast<float>(width) / height : 1.0f;
    Mat4 view = Mat4::lookAt(eye, camera.target, Vec3{0, 1, 0});
    Mat4 proj = Mat4::perspective(radians(camera.fovYDegrees), aspect,
                                  camera.nearPlane, camera.farPlane);
    Mat4 viewProj = proj * view;

    DirectionalLight light;
    reg.each<DirectionalLight>([&](Entity, const DirectionalLight& l) { light = l; });
    Vec3 lightDir = (-light.direction).normalized(); // toward the light

    // Sky background. Procedural sky evaluates skyRadiance per pixel ray
    // (sun disc + haze); flat gradient is the pre-v0.5 fallback. Lambert
    // uses display-space colors directly; PBR tone maps linear radiance.
    {
        Vec3 forward = (camera.target - eye).normalized();
        Vec3 right = forward.cross(Vec3{0, 1, 0}).normalized();
        Vec3 up = right.cross(forward);
        float tanHalf = std::tan(radians(camera.fovYDegrees) * 0.5f);
        Vec3 skyTop = pbr ? Vec3{0.05f, 0.17f, 0.65f} : Vec3{0.25f, 0.45f, 0.85f};
        Vec3 skyBottom = pbr ? Vec3{0.65f, 0.75f, 0.93f} : Vec3{0.85f, 0.90f, 0.98f};
        for (int y = 0; y < height; ++y) {
            float ndcY = height > 1 ? 1.0f - 2.0f * y / (height - 1) : 0;
            for (int x = 0; x < width; ++x) {
                Vec3 c;
                if (settings.proceduralSky) {
                    float ndcX = width > 1 ? 2.0f * x / (width - 1) - 1.0f : 0;
                    Vec3 dir = (forward + right * (ndcX * tanHalf * aspect) +
                                up * (ndcY * tanHalf)).normalized();
                    c = skyRadiance(dir, lightDir, light.color);
                    if (!pbr && !deferTone) c = {clampf(c.x, 0, 1), clampf(c.y, 0, 1),
                                            clampf(c.z, 0, 1)};
                } else {
                    float t = height > 1 ? static_cast<float>(y) / (height - 1) : 0;
                    c = skyTop * (1 - t) + skyBottom * t;
                }
                if (pbr && !deferTone) c = acesToneMap(c, settings.exposure);
                img.at(x, y) = c;
            }
        }
    }
    struct ResolvedPoint { Vec3 pos; Vec3 color; float intensity; float range; };
    std::vector<ResolvedPoint> points;
    reg.each<PointLight>([&](Entity e, const PointLight& p) {
        points.push_back({scene.worldMatrix(e).transformPoint(Vec3{}),
                          p.color, p.intensity, p.range});
    });

    RenderStats local;
    ShadowMap shadow;
    if (settings.shadows) {
        // CPU shadow map capped at 1024 for speed; GL uses the requested size.
        shadow = renderShadowMap(scene, lightDir,
                                 std::min(settings.shadowMapSize, 1024));
        local.shadowMapRendered = shadow.valid;
    }

    // Main pass: distance LOD selection, then conservative frustum
    // culling against the camera frustum. Local mesh bounds are computed
    // once per mesh per frame and cached in this map. The shadow pass
    // above intentionally draws every caster at full detail.
    const Frustum frustum = Frustum::fromViewProjection(viewProj);
    std::unordered_map<int, Aabb> boundsCache;
    reg.each<MeshRenderer>([&](Entity e, const MeshRenderer& mr) {
        Mat4 world = scene.worldMatrix(e);
        int meshId = detail::selectRenderMeshId(
            scene, mr, eye, world.transformPoint(Vec3{}),
            settings.lodDistanceScale);
        const Mesh* mesh = scene.mesh(meshId);
        if (!mesh) return;
        if (settings.frustumCulling) {
            auto it = boundsCache.find(meshId);
            if (it == boundsCache.end())
                it = boundsCache.emplace(meshId, meshLocalBounds(*mesh)).first;
            if (!frustum.intersects(transformAabb(it->second, world))) {
                local.entitiesCulled++;
                local.trianglesCulled += mesh->triangleCount();
                return;
            }
        }
        Mat4 normalMat = world.inverse().transposed();
        local.entitiesDrawn++;
        local.drawCalls++; // no instancing on CPU: one "draw" per entity
        for (std::size_t i = 0; i + 2 < mesh->indices.size(); i += 3) {
            local.trianglesSubmitted++;
            ClipVertex cv[3];
            bool behind = false;
            for (int k = 0; k < 3; ++k) {
                const Vertex& v = mesh->vertices[mesh->indices[i + k]];
                Vec3 worldPos = world.transformPoint(v.position);
                cv[k].worldPos = worldPos;
                cv[k].clip = viewProj * Vec4(worldPos, 1.0f);
                cv[k].worldNormal = normalMat.transformDirection(v.normal).normalized();
                cv[k].uv = {v.uv.x * mr.uvScale.x, v.uv.y * mr.uvScale.y};
                cv[k].color = v.color;
                if (cv[k].clip.w <= camera.nearPlane) behind = true;
            }
            if (behind) continue; // no near-plane clipping, skip whole triangle

            Vec2 screen[3];
            float invW[3], ndcZ[3];
            for (int k = 0; k < 3; ++k) {
                invW[k] = 1.0f / cv[k].clip.w;
                float ndcX = cv[k].clip.x * invW[k];
                float ndcY = cv[k].clip.y * invW[k];
                ndcZ[k] = cv[k].clip.z * invW[k];
                screen[k] = {(ndcX * 0.5f + 0.5f) * (width - 1),
                             (0.5f - ndcY * 0.5f) * (height - 1)};
            }
            float area = edge(screen[0], screen[1], screen[2]);
            if (area <= 0) continue; // backface / degenerate (CCW front faces)
            local.trianglesDrawn++;
            const Texture* albedoTex = scene.texture(mr.albedoTextureId);
            // Per-pixel LOD from screen-space UV derivatives (barycentric
            // gradients are constant per triangle; perspective divide is
            // handled analytically), matching GL mip selection closely.
            float dw0dx = (screen[2].y - screen[1].y) / area;
            float dw1dx = (screen[0].y - screen[2].y) / area;
            float dw2dx = (screen[1].y - screen[0].y) / area;
            float dw0dy = -(screen[2].x - screen[1].x) / area;
            float dw1dy = -(screen[0].x - screen[2].x) / area;
            float dw2dy = -(screen[1].x - screen[0].x) / area;
            auto uvDeriv = [&](float dw0, float dw1, float dw2, float& dqx,
                               float& dqy, float& dr) {
                dqx = cv[0].uv.x * invW[0] * dw0 + cv[1].uv.x * invW[1] * dw1 +
                      cv[2].uv.x * invW[2] * dw2;
                dqy = cv[0].uv.y * invW[0] * dw0 + cv[1].uv.y * invW[1] * dw1 +
                      cv[2].uv.y * invW[2] * dw2;
                dr = invW[0] * dw0 + invW[1] * dw1 + invW[2] * dw2;
            };
            float dqxDx = 0, dqyDx = 0, drDx = 0, dqxDy = 0, dqyDy = 0, drDy = 0;
            if (albedoTex && albedoTex->valid()) {
                uvDeriv(dw0dx, dw1dx, dw2dx, dqxDx, dqyDx, drDx);
                uvDeriv(dw0dy, dw1dy, dw2dy, dqxDy, dqyDy, drDy);
            }
            int minX = std::max(0, static_cast<int>(std::floor(
                std::min({screen[0].x, screen[1].x, screen[2].x}))));
            int maxX = std::min(width - 1, static_cast<int>(std::ceil(
                std::max({screen[0].x, screen[1].x, screen[2].x}))));
            int minY = std::max(0, static_cast<int>(std::floor(
                std::min({screen[0].y, screen[1].y, screen[2].y}))));
            int maxY = std::min(height - 1, static_cast<int>(std::ceil(
                std::max({screen[0].y, screen[1].y, screen[2].y}))));
            for (int y = minY; y <= maxY; ++y) {
                Vec2 rowStart{static_cast<float>(minX), static_cast<float>(y)};
                float w0 = edge(screen[1], screen[2], rowStart) / area;
                float w1 = edge(screen[2], screen[0], rowStart) / area;
                float w2 = edge(screen[0], screen[1], rowStart) / area;
                for (int x = minX; x <= maxX; ++x, w0 += dw0dx, w1 += dw1dx,
                     w2 += dw2dx) {
                    if (w0 < 0 || w1 < 0 || w2 < 0) continue;
                    float z = w0 * ndcZ[0] + w1 * ndcZ[1] + w2 * ndcZ[2];
                    std::size_t idx = static_cast<std::size_t>(y) * width + x;
                    if (z >= depth[idx]) continue;
                    float denom = w0 * invW[0] + w1 * invW[1] + w2 * invW[2];
                    auto interp = [&](Vec3 a, Vec3 b, Vec3 c) {
                        return (a * (w0 * invW[0]) + b * (w1 * invW[1]) +
                                c * (w2 * invW[2])) / denom;
                    };
                    Vec3 normal = interp(cv[0].worldNormal, cv[1].worldNormal,
                                         cv[2].worldNormal).normalized();
                    Vec3 fragPos = interp(cv[0].worldPos, cv[1].worldPos, cv[2].worldPos);
                    float shadowFactor = shadow.sample(fragPos, normal, lightDir);
                    Vec2 uv{(cv[0].uv.x * (w0 * invW[0]) +
                             cv[1].uv.x * (w1 * invW[1]) +
                             cv[2].uv.x * (w2 * invW[2])) / denom,
                            (cv[0].uv.y * (w0 * invW[0]) +
                             cv[1].uv.y * (w1 * invW[1]) +
                             cv[2].uv.y * (w2 * invW[2])) / denom};
                    Vec3 albedo = mr.baseColor.hadamard(
                        interp(cv[0].color, cv[1].color, cv[2].color));
                    if (albedoTex && albedoTex->valid()) {
                        float dudx = (dqxDx - uv.x * drDx) / denom;
                        float dvdx = (dqyDx - uv.y * drDx) / denom;
                        float dudy = (dqxDy - uv.x * drDy) / denom;
                        float dvdy = (dqyDy - uv.y * drDy) / denom;
                        float tw = static_cast<float>(albedoTex->width());
                        float th = static_cast<float>(albedoTex->height());
                        float rhoX = std::sqrt(dudx * dudx * tw * tw +
                                               dvdx * dvdx * th * th);
                        float rhoY = std::sqrt(dudy * dudy * tw * tw +
                                               dvdy * dvdy * th * th);
                        float rho = std::max(rhoX, rhoY);
                        float texLod = rho > 1.0f ? std::log2(rho) : 0.0f;
                        // PBR: sRGB texel decoded to linear. Lambert is
                        // display-space and uses the texel as-is.
                        Vec3 texel = pbr ? albedoTex->sampleLinear(uv.x, uv.y, texLod)
                                         : albedoTex->sample(uv.x, uv.y, texLod);
                        albedo = albedo.hadamard(texel);
                    }
                    Vec3 lit, ambientContribution;
                    if (pbr) {
                        Vec3 viewDir = (eye - fragPos).normalized();
                        Vec3 f0 = Vec3{0.04f, 0.04f, 0.04f} * (1.0f - mr.metallic) +
                                  albedo * mr.metallic;
                        // Hemisphere ambient from sky colors + tinted env
                        // reflection for metals (v0.5, replaces constant).
                        Vec3 hemi = hemisphereAmbient(normal);
                        lit = albedo.hadamard(hemi) * (1.0f - mr.metallic) +
                              f0.hadamard(hemi) * 1.1f;
                        if (aoEnabled) ambientContribution=lit;
                        lit += pbrDirect(albedo, mr.roughness, mr.metallic,
                                         normal, viewDir, lightDir,
                                         light.color * (light.intensity * shadowFactor));
                        for (const auto& pt : points) {
                            Vec3 toLight = pt.pos - fragPos;
                            float dist = toLight.length();
                            if (dist > pt.range || dist <= 0) continue;
                            float atten = 1.0f - dist / pt.range;
                            lit += pbrDirect(albedo, mr.roughness, mr.metallic,
                                             normal, viewDir, toLight / dist,
                                             pt.color * (pt.intensity * atten * atten));
                        }
                    } else {
                        float diffuse = std::max(0.0f, normal.dot(lightDir)) *
                                        light.intensity * shadowFactor;
                        lit = albedo.hadamard(light.color) * (0.25f + diffuse);
                        for (const auto& pt : points) {
                            Vec3 toLight = pt.pos - fragPos;
                            float dist = toLight.length();
                            if (dist > pt.range || dist <= 0) continue;
                            float atten = 1.0f - dist / pt.range;
                            float d = std::max(0.0f, normal.dot(toLight / dist)) *
                                      pt.intensity * atten * atten;
                            lit += albedo.hadamard(pt.color) * d;
                        }
                    }
                    // Emissive adds in linear space before tone mapping /
                    // clamping (deferred to the post chain when post is
                    // on, so bright emissive can bloom). Default black.
                    lit += mr.emissive * mr.emissiveIntensity;
                    if (!deferTone) {
                        lit = pbr ? acesToneMap(lit, settings.exposure)
                                  : Vec3{clampf(lit.x, 0, 1), clampf(lit.y, 0, 1),
                                         clampf(lit.z, 0, 1)};
                    }
                    if (aoEnabled) {
                        aoNormal[idx]=view.transformDirection(normal);
                        aoAmbient[idx]=ambientContribution;
                    }
                    depth[idx] = z;
                    img.at(x, y) = lit;
                }
            }
        }
    });

    // Subtract only the approximate indirect/environment term, not direct
    // light, emissive materials, sky, or later particle billboards.
    if (aoEnabled) {
        const auto aoStart=std::chrono::steady_clock::now();
        detail::AmbientOcclusionSampler sampler(depth,width,height,proj,settings.ambientOcclusion);
        if (sampler.valid()) {
            local.ambientOcclusionApplied=true;
            for (int y=0;y<height;++y) for (int x=0;x<width;++x) {
                const auto idx=static_cast<std::size_t>(y)*width+x;
                const auto ambient=aoAmbient[idx];
                if (ambient.x<=0.0f && ambient.y<=0.0f && ambient.z<=0.0f) continue;
                const float occlusion=sampler.occlusion(x,y,aoNormal[idx]);
                if (occlusion>1.0e-6f) {
                    img.pixels[idx]=img.pixels[idx]-ambient*occlusion;
                    ++local.ambientOccludedPixels;
                }
            }
        }
        local.ambientOcclusionMilliseconds=std::chrono::duration<double,std::milli>(
            std::chrono::steady_clock::now()-aoStart).count();
        // Preserve the exact old tone mapping when AO is the only feature.
        if (!post) for (auto& pixel:img.pixels) pixel=acesToneMap(pixel,settings.exposure);
    }

    // Post chain over the linear HDR buffer (sky + meshes). Particles
    // blend afterwards in display space, so they neither bloom nor get
    // graded/vignetted in the software renderer (the GL renderer draws
    // them into its HDR target instead; see RenderSettings::particles).
    if (post) {
        applyPostProcessing(img, settings, pbr);
        local.postApplied = true;
        local.hdrTarget = true; // float linear buffer
    }

    // Particle billboards: alpha-blended discs, depth-tested against the
    // opaque depth buffer, drawn back-to-front, no depth write.
    if (settings.particles && settings.particles->aliveCount() > 0) {
        const auto& parts = settings.particles->particles();
        std::vector<std::size_t> order(parts.size());
        for (std::size_t i = 0; i < parts.size(); ++i) order[i] = i;
        Vec3 forward = (camera.target - eye).normalized();
        std::sort(order.begin(), order.end(), [&](std::size_t a, std::size_t b) {
            return (parts[a].position - eye).dot(forward) >
                   (parts[b].position - eye).dot(forward);
        });
        float focal = (height * 0.5f) /
                      std::tan(radians(camera.fovYDegrees) * 0.5f);
        for (std::size_t idx : order) {
            const Particle& pt = parts[idx];
            float alpha = clampf(pt.alpha(), 0.0f, 1.0f);
            if (alpha <= 0.001f) continue;
            Vec4 clip = viewProj * Vec4(pt.position, 1.0f);
            if (clip.w <= camera.nearPlane) continue;
            float cx = (clip.x / clip.w * 0.5f + 0.5f) * (width - 1);
            float cy = (0.5f - clip.y / clip.w * 0.5f) * (height - 1);
            float ndcZ = clip.z / clip.w;
            float radiusPx = std::max(0.75f, pt.size() * 0.5f * focal / clip.w);
            int minX = std::max(0, static_cast<int>(std::floor(cx - radiusPx)));
            int maxX = std::min(width - 1,
                                static_cast<int>(std::ceil(cx + radiusPx)));
            int minY = std::max(0, static_cast<int>(std::floor(cy - radiusPx)));
            int maxY = std::min(height - 1,
                                static_cast<int>(std::ceil(cy + radiusPx)));
            Vec3 col = pt.color();
            bool drew = false;
            for (int y = minY; y <= maxY; ++y) {
                for (int x = minX; x <= maxX; ++x) {
                    float dx = (x - cx) / radiusPx;
                    float dy = (y - cy) / radiusPx;
                    float r2 = dx * dx + dy * dy;
                    if (r2 > 1.0f) continue;
                    std::size_t di = static_cast<std::size_t>(y) * width + x;
                    if (ndcZ >= depth[di]) continue;
                    float falloff = 1.0f - r2;
                    float a = alpha * falloff * falloff;
                    Vec3& dst = img.at(x, y);
                    dst = col * a + dst * (1.0f - a);
                    drew = true;
                }
            }
            if (drew) ++local.particlesDrawn;
        }
    }

    auto end = std::chrono::steady_clock::now();
    local.milliseconds = std::chrono::duration<double, std::milli>(end - start).count();
    if (stats) *stats = local;
    return img;
}

} // namespace engine
