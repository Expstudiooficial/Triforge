#pragma once
#include "engine/Scene.h"
#include "engine/AmbientOcclusion.h"
#include <string>
#include <vector>

namespace engine {

// Float RGB framebuffer, row 0 = top.
struct Image {
    int width = 0;
    int height = 0;
    std::vector<Vec3> pixels;
    Image() = default;
    Image(int w, int h) : width(w), height(h), pixels(static_cast<std::size_t>(w) * h) {}
    Vec3& at(int x, int y) { return pixels[static_cast<std::size_t>(y) * width + x]; }
    Vec3 at(int x, int y) const { return pixels[static_cast<std::size_t>(y) * width + x]; }
    bool savePPM(const std::string& path) const; // binary P6
};

class ParticleSystem;

struct RenderStats {
    std::size_t entitiesDrawn = 0;
    std::size_t trianglesSubmitted = 0;
    std::size_t trianglesDrawn = 0;
    std::size_t particlesDrawn = 0;
    double milliseconds = 0;
    bool shadowMapRendered = false; // directional shadow pass ran this frame
    // v0.8 culling/instancing accounting. All counts describe the MAIN
    // pass only: the shadow pass, sky and particles are not counted in
    // drawCalls, and shadow casters are never frustum-culled (an entity
    // outside the camera frustum can still cast into view).
    std::size_t entitiesCulled = 0;   // skipped by frustum culling
    std::size_t trianglesCulled = 0;  // their (LOD-selected) triangles
    std::size_t drawCalls = 0;        // main-pass mesh draw calls issued
    std::size_t instancedDrawCalls = 0; // subset issued as instanced draws
    std::size_t instancesDrawn = 0;   // entities drawn via instanced calls
    // Post-processing accounting. postApplied is true only when the post
    // chain actually ran this frame (requested via RenderSettings and the
    // renderer could allocate its targets; the GL renderer falls back to a
    // direct non-post draw, both flags false, if it cannot). hdrTarget is
    // true when the scene was rendered into a linear HDR buffer first:
    // always true for the software renderer when post runs (float buffer),
    // and for GL only when the RGBA16F FBO was actually used (false when
    // it fell back to an RGBA8 target, which clamps scene radiance to
    // [0,1] before post, so bloom only sees near-white pixels).
    bool postApplied = false;
    bool hdrTarget = false;
    // CPU feature only until a native depth/normal pass is implemented.
    bool ambientOcclusionApplied = false;
    std::size_t ambientOccludedPixels = 0;
    double ambientOcclusionMilliseconds = 0;
};

// Shading model shared by the software rasterizer and the OpenGL renderer
// (same formulas in C++ and GLSL, so frames stay close).
//  - Lambert: v0.1-v0.3 model, ambient 0.25 + Lambert diffuse, clamped.
//    Kept as a fallback/comparison mode.
//  - Pbr: Cook-Torrance GGX direct lighting using MeshRenderer
//    roughness/metallic, constant ambient/environment approximation,
//    ACES-approx tone mapping + gamma. Base colors are treated as linear.
// Both models add MeshRenderer emissive * emissiveIntensity to the lit
// color before tone mapping (PBR) / clamping (Lambert), so emissive
// surfaces glow and, with bloom on, bleed light. Default emissive is
// black, which leaves shading unchanged.
enum class ShadingModel { Lambert, Pbr };

struct RenderSettings {
    ShadingModel shading = ShadingModel::Pbr;
    bool shadows = true;      // single directional shadow map, 3x3 PCF
    float exposure = 0.85f;    // PBR tone-mapping exposure
    int shadowMapSize = 1024; // texels per side (GL + software)
    bool proceduralSky = true; // sun disc + horizon haze (v0.5); false = flat gradient
    // Optional CPU particles drawn as alpha-blended billboards after the
    // opaque pass (depth-tested, no depth write, back-to-front). Particle
    // color/alpha are display-space (emissive). Without post-processing
    // they blend after tone mapping in both renderers. With post on, the
    // software renderer still blends them after the post chain (display
    // space, so they neither bloom nor get graded), while the GL renderer
    // draws them into the HDR target, so they are tone mapped / graded /
    // vignetted with the scene and can contribute to bloom. Caller owns
    // the system and steps it.
    const ParticleSystem* particles = nullptr;
    // v0.8: conservative per-entity frustum culling in the main pass of
    // both renderers (world AABB of the LOD-selected mesh vs the camera
    // frustum). Never culls visible geometry; the shadow pass is not
    // culled. Disable only for debugging/comparison.
    bool frustumCulling = true;
    // v0.8: GL renderer groups main-pass draws sharing mesh+material+
    // texture into glDrawElementsInstanced calls. The software renderer
    // has no instancing and ignores this. Opaque depth-tested draws are
    // reordered by group, which only matters for exact depth ties.
    bool instancing = true;
    // v0.8: multiplies every MeshRenderer::lodDistance threshold
    // (>1 keeps full detail farther away, <1 switches sooner).
    // Non-positive values are treated as 1.
    float lodDistanceScale = 1.0f;
    // ---- Post-processing -------------------------------------------------
    // All defaults are neutral: with every field at its default,
    // postEnabled() is false and both renderers take the exact pre-post
    // direct path (byte-identical software output). When any feature is
    // on, sky + meshes render into a linear HDR buffer with tone mapping
    // deferred (PBR) / clamping deferred (Lambert), then, in order:
    // bloom composite (linear), ACES tone mapping (PBR only; Lambert
    // clamps), saturation/contrast grading, vignette, FXAA. The same
    // formulas run in C++ (software) and GLSL (GL).
    bool bloom = false;          // bright-pass + separable blur glow
    float bloomThreshold = 1.0f; // linear luminance where bloom starts
                                 // (soft knee below it); clamped to >= 0
    float bloomIntensity = 0.6f; // linear strength of the blurred glow;
                                 // clamped to >= 0
    bool fxaa = false;           // simple luminance-edge FXAA (display space)
    float vignette = 0.0f;       // corner darkening strength, clamped [0,1]
    float saturation = 1.0f;     // 0 = grayscale, 1 = neutral, >1 = vivid;
                                 // clamped to >= 0
    float contrast = 1.0f;       // around 0.5 gray, 1 = neutral;
                                 // clamped to >= 0
    // Separate CPU depth-derived ambient occlusion feature. It is not
    // part of postEnabled(): native backends do not implement it yet.
    AmbientOcclusionSettings ambientOcclusion;
    // True when any post feature deviates from its neutral default and
    // the HDR + post path should run. Exact comparisons: the defaults
    // are exact, and any deliberate change (even tiny) enables post.
    bool postEnabled() const {
        return bloom || fxaa || vignette != 0.0f || saturation != 1.0f ||
               contrast != 1.0f;
    }
};

// ---- Bounds / frustum helpers (shared by both renderers) -----------------
struct Aabb {
    Vec3 min{};
    Vec3 max{};
    bool valid = false; // false for an empty mesh: never culled
    Vec3 center() const { return (min + max) * 0.5f; }
    Vec3 extents() const { return (max - min) * 0.5f; }
};

// Local-space bounds over all mesh vertices (invalid when no vertices).
Aabb meshLocalBounds(const Mesh& mesh);
// Conservative world AABB: transforms all 8 corners and re-bounds them.
Aabb transformAabb(const Aabb& bounds, const Mat4& world);

// Camera frustum extracted from a view-projection matrix (Gribb-Hartmann).
// Planes point inward: a point is inside when n.p + d >= 0 for all planes.
struct Frustum {
    struct Plane {
        Vec3 normal{};
        float d = 0;
    };
    Plane planes[6]; // left, right, bottom, top, near, far
    static Frustum fromViewProjection(const Mat4& viewProj);
    // Conservative p-vertex test: false only when the box is fully
    // outside some plane. Invalid bounds always intersect.
    bool intersects(const Aabb& bounds) const;
};

namespace detail {
// Mesh id to draw in the main pass: the LOD mesh when the entity origin
// is beyond lodDistance * lodDistanceScale from the camera and the LOD
// mesh exists and is non-empty, otherwise MeshRenderer::meshId.
int selectRenderMeshId(const Scene& scene, const MeshRenderer& mr, Vec3 cameraPos,
                       Vec3 entityWorldPos, float lodDistanceScale);
} // namespace detail

// Procedural sky radiance (linear space) for a view direction: zenith/
// horizon/ground gradient, horizon haze, sun disc + glow around the
// directional light direction. Mirrored exactly in GLSL.
Vec3 skyRadiance(Vec3 dir, Vec3 sunDir, Vec3 sunColor);
// Hemisphere ambient approximation derived from the sky colors: sky tint
// from above, warm ground bounce from below. Replaces the v0.4 constant
// ambient in PBR shading (Lambert fallback keeps its flat ambient).
Vec3 hemisphereAmbient(Vec3 normal);

// Deterministic CPU rasterizer: depth buffer, perspective-correct normal/
// position/UV interpolation, procedural sky, textured PBR or Lambert
// shading, directional shadow map. Fallback/test renderer, not a GPU one.
class SoftwareRenderer {
public:
    Image render(const Scene& scene, Entity cameraEntity, int width, int height,
                 RenderStats* stats = nullptr,
                 const RenderSettings& settings = {}) const;
};

} // namespace engine
