#include "engine/Animation.h"
#include "engine/Audio.h"
#include "engine/CameraController.h"
#include "engine/FrameLoop.h"
#include "engine/Game.h"
#include "engine/Hud.h"
#include "engine/Script.h"
#include "engine/GlRenderer.h"
#include "engine/GltfLoader.h"
#include "engine/Input.h"
#include "engine/Platform.h"
#include "engine/Particles.h"
#include "engine/Physics.h"
#include "engine/PlayLoop.h"
#include "engine/RHI.h"
#include "engine/Renderer.h"
#include "engine/VulkanProbe.h"
#include "engine/Scene.h"
#include "engine/SceneLoader.h"
#include "engine/Terrain.h"
#include "engine/Texture.h"
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <chrono>
#include <cstring>
#include <string>
#include <utility>
#include <vector>

using namespace engine;

static bool endsWith(const std::string& s, const char* suffix) {
    std::size_t n = std::strlen(suffix);
    return s.size() >= n && s.compare(s.size() - n, n, suffix) == 0;
}

struct LoadedScene {
    Scene scene;
    Entity camera = kInvalidEntity;
    bool ok = false;
};

static LoadedScene buildBuiltinScene() {
    LoadedScene loaded;
    Scene& scene = loaded.scene;
    int cubeMesh = scene.addMesh(makeCube(1.6f));
    int planeMesh = scene.addMesh(makePlane(14.0f));
    Entity ground = scene.createEntity({0, -0.8f, 0});
    scene.registry().add<MeshRenderer>(ground, {planeMesh, {0.35f, 0.55f, 0.35f}, 0.9f, 0.0f});
    Entity cube = scene.createEntity({0, 0.1f, 0});
    if (auto* t = scene.registry().get<Transform>(cube))
        t->rotation = Quaternion::axisAngle({0, 1, 0}, radians(32.0f)) *
                      Quaternion::axisAngle({1, 0, 0}, radians(14.0f));
    scene.registry().add<MeshRenderer>(cube, {cubeMesh, {0.85f, 0.35f, 0.20f}, 0.45f, 0.0f});
    Entity child = scene.createEntity({1.7f, 1.1f, 0});
    scene.setParent(child, cube);
    if (auto* t = scene.registry().get<Transform>(child)) t->scale = {0.35f, 0.35f, 0.35f};
    scene.registry().add<MeshRenderer>(child, {cubeMesh, {0.20f, 0.45f, 0.90f}, 0.25f, 0.0f});
    Entity sun = scene.createEntity();
    scene.registry().add<DirectionalLight>(sun, {{-0.5f, -1.0f, -0.35f}, {1, 0.97f, 0.92f}, 1.4f});
    loaded.camera = scene.createEntity({0, 2.2f, 6.5f});
    scene.registry().add<Camera>(loaded.camera, {58.0f, 0.1f, 100.0f, {0, 0, 0}});
    loaded.ok = true;
    return loaded;
}

// PBR material + texture demo (v0.5): checker-textured ground with mip
// fade, gradient-textured cube, rough/smooth/gold/chrome spheres,
// shadows, and the procedural sun visible upper-left.
static LoadedScene buildDemoScene() {
    LoadedScene loaded;
    Scene& scene = loaded.scene;
    int sphere = scene.addMesh(makeSphere(0.55f, 48, 32));
    int cube = scene.addMesh(makeCube(1.1f));
    int plane = scene.addMesh(makePlane(16.0f));
    int checker = scene.addTexture(makeCheckerTexture(
        256, 8, {0.85f, 0.87f, 0.85f}, {0.20f, 0.38f, 0.55f}, "ground-checker"));
    int gradient = scene.addTexture(makeGradientTexture(
        256, 256, {0.95f, 0.60f, 0.20f}, {0.25f, 0.35f, 0.85f}, "cube-gradient"));
    Entity ground = scene.createEntity({0, -0.55f, -1.0f});
    MeshRenderer groundMr{plane, {1, 1, 1}, 0.95f, 0.0f};
    groundMr.albedoTextureId = checker;
    groundMr.uvScale = {10.0f, 10.0f};
    scene.registry().add<MeshRenderer>(ground, groundMr);
    struct Ball { Vec3 pos; Vec3 color; float roughness; float metallic; };
    const Ball balls[] = {
        {{-2.4f, 0.0f, 0}, {0.80f, 0.15f, 0.12f}, 0.90f, 0.0f},  // rough red
        {{-0.8f, 0.0f, 0}, {0.10f, 0.25f, 0.85f}, 0.15f, 0.0f},  // smooth blue
        {{0.8f, 0.0f, 0}, {1.00f, 0.71f, 0.29f}, 0.25f, 1.0f},   // gold metal
        {{2.4f, 0.0f, 0}, {0.90f, 0.92f, 0.95f}, 0.05f, 1.0f},   // chrome-ish
    };
    for (const Ball& b : balls) {
        Entity e = scene.createEntity(b.pos);
        scene.registry().add<MeshRenderer>(e, {sphere, b.color, b.roughness, b.metallic});
    }
    Entity box = scene.createEntity({0, 1.35f, -1.6f});
    if (auto* t = scene.registry().get<Transform>(box))
        t->rotation = Quaternion::axisAngle({0, 1, 0}, radians(30.0f));
    MeshRenderer boxMr{cube, {1, 1, 1}, 0.4f, 0.0f};
    boxMr.albedoTextureId = gradient;
    scene.registry().add<MeshRenderer>(box, boxMr);
    Entity sun = scene.createEntity();
    // Toward the sun: upper-left, in frame, so the disc/glow is visible.
    scene.registry().add<DirectionalLight>(
        sun, {{0.32f, -0.14f, 0.68f}, {1, 0.94f, 0.85f}, 1.9f});
    Entity fill = scene.createEntity({3, 3, 6});
    scene.registry().add<PointLight>(fill, {{0.75f, 0.85f, 1.0f}, 0.9f, 20.0f});
    loaded.camera = scene.createEntity({0, 1.9f, 7.5f});
    scene.registry().add<Camera>(loaded.camera, {55.0f, 0.1f, 100.0f, {0, 0.1f, 0}});
    loaded.ok = true;
    return loaded;
}

// Physics demo (v0.6): cubes and spheres fall, bounce, stack and settle
// on a static ground box. Simulated 3 s at fixed 1/60 before rendering.
static LoadedScene buildPhysicsDemoScene(std::vector<Entity>& bodies) {
    LoadedScene loaded;
    Scene& scene = loaded.scene;
    int cube = scene.addMesh(makeCube(0.8f));
    int sphere = scene.addMesh(makeSphere(0.42f, 40, 28));
    int plane = scene.addMesh(makePlane(14.0f));
    int checker = scene.addTexture(makeCheckerTexture(
        256, 8, {0.82f, 0.84f, 0.82f}, {0.25f, 0.42f, 0.58f}, "phys-checker"));
    Entity ground = scene.createEntity({0, -0.5f, -1.0f});
    MeshRenderer groundMr{plane, {1, 1, 1}, 0.95f, 0.0f};
    groundMr.albedoTextureId = checker;
    groundMr.uvScale = {8.0f, 8.0f};
    scene.registry().add<MeshRenderer>(ground, groundMr);
    Collider groundCol;
    groundCol.halfExtents = {7.0f, 0.5f, 7.0f};
    scene.registry().add<Collider>(ground, groundCol);
    RigidBody groundBody;
    groundBody.isStatic = true;
    groundBody.friction = 0.8f;
    scene.registry().add<RigidBody>(ground, groundBody);
    struct Drop { Vec3 pos; bool ball; Vec3 color; float restitution; };
    const Drop drops[] = {
        {{-1.6f, 2.6f, -0.6f}, false, {0.85f, 0.35f, 0.20f}, 0.25f},
        {{-1.55f, 4.2f, -0.6f}, false, {0.20f, 0.45f, 0.90f}, 0.25f},
        {{-0.2f, 3.2f, -0.9f}, true, {0.90f, 0.75f, 0.25f}, 0.55f},
        {{0.9f, 2.2f, -0.4f}, false, {0.30f, 0.80f, 0.40f}, 0.2f},
        {{1.9f, 3.8f, -1.1f}, true, {0.85f, 0.30f, 0.75f}, 0.65f},
        {{0.3f, 5.0f, -1.4f}, false, {0.95f, 0.60f, 0.15f}, 0.3f},
    };
    for (const Drop& d : drops) {
        Entity e = scene.createEntity(d.pos);
        scene.registry().add<MeshRenderer>(
            e, {d.ball ? sphere : cube, d.color, 0.45f, 0.0f});
        Collider col;
        col.shape = d.ball ? ColliderShape::Sphere : ColliderShape::Box;
        col.radius = 0.42f;
        col.halfExtents = {0.4f, 0.4f, 0.4f};
        scene.registry().add<Collider>(e, col);
        RigidBody body;
        body.mass = 1.0f;
        body.restitution = d.restitution;
        body.friction = 0.6f;
        scene.registry().add<RigidBody>(e, body);
        bodies.push_back(e);
    }
    Entity sun = scene.createEntity();
    scene.registry().add<DirectionalLight>(
        sun, {{-0.55f, -1.0f, -0.35f}, {1, 0.97f, 0.92f}, 1.5f});
    loaded.camera = scene.createEntity({0, 2.4f, 7.5f});
    scene.registry().add<Camera>(loaded.camera, {55.0f, 0.1f, 100.0f, {0, 0.4f, -0.8f}});
    loaded.ok = true;
    return loaded;
}

// Particle demo (v0.6): fountain + sparks emitters over a ground plane.
static LoadedScene buildParticleDemoScene() {
    LoadedScene loaded;
    Scene& scene = loaded.scene;
    int plane = scene.addMesh(makePlane(14.0f));
    int cube = scene.addMesh(makeCube(0.7f));
    Entity ground = scene.createEntity({0, -0.35f, -1.0f});
    scene.registry().add<MeshRenderer>(ground, {plane, {0.30f, 0.38f, 0.45f}, 0.9f, 0.0f});
    Entity base = scene.createEntity({-1.3f, 0.0f, -0.8f});
    scene.registry().add<MeshRenderer>(base, {cube, {0.45f, 0.48f, 0.55f}, 0.6f, 0.2f});
    Entity fountain = scene.createEntity({-1.3f, 0.4f, -0.8f});
    ParticleEmitter fountainCfg = makeFountainEmitter();
    fountainCfg.startSize = 0.16f;
    fountainCfg.endSize = 0.05f;
    scene.registry().add<ParticleEmitter>(fountain, fountainCfg);
    Entity sparks = scene.createEntity({1.4f, 0.2f, -0.8f});
    ParticleEmitter sparksCfg = makeSparksEmitter();
    sparksCfg.startSize = 0.11f;
    sparksCfg.endSize = 0.03f;
    scene.registry().add<ParticleEmitter>(sparks, sparksCfg);
    Entity sun = scene.createEntity();
    scene.registry().add<DirectionalLight>(
        sun, {{-0.5f, -1.0f, -0.35f}, {1, 0.97f, 0.92f}, 1.3f});
    loaded.camera = scene.createEntity({0, 2.0f, 7.0f});
    scene.registry().add<Camera>(loaded.camera, {55.0f, 0.1f, 100.0f, {0, 0.8f, -0.8f}});
    loaded.ok = true;
    return loaded;
}


// Audio demo (v0.7): synth chord + noise + positional tone mixed offline
// through scene AudioSources, saved as WAV with measured peak/RMS. Real
// device output is probed honestly (ALSA may have no device here).
static int runAudioDemo(const std::string& outputPath) {
    AudioEngine audio(44100);
    int chord = audio.addClip(makeChord({261.63, 329.63, 392.00}, 2.0, 44100,
                                        Waveform::Sine, 0.55));
    int noise = audio.addClip(makeNoise(2.0, 44100, 7, 0.18, 0.08));
    int beep = audio.addClip(makeTone(880.0, 0.5, 44100, Waveform::Triangle, 0.4));
    Scene scene;
    Entity listener = scene.createEntity({0, 0, 0});
    scene.registry().add<AudioListener>(listener, {0.9f});
    Entity music = scene.createEntity({0, 0, -3});
    AudioSource musicSrc;
    musicSrc.clipId = chord; musicSrc.playing = true; musicSrc.loop = true;
    musicSrc.positional = true; musicSrc.volume = 0.9f;
    scene.registry().add<AudioSource>(music, musicSrc);
    Entity wind = scene.createEntity({-6, 1, -2});
    AudioSource windSrc;
    windSrc.clipId = noise; windSrc.playing = true; windSrc.loop = true;
    windSrc.positional = true; windSrc.volume = 0.7f;
    scene.registry().add<AudioSource>(wind, windSrc);
    Entity bell = scene.createEntity({3, 0, -1});
    AudioSource bellSrc;
    bellSrc.clipId = beep; bellSrc.playing = true; bellSrc.positional = true;
    scene.registry().add<AudioSource>(bell, bellSrc);

    std::vector<float> mix = audio.mixScene(scene, 2.0);
    AudioStats stats = measureAudio(mix, 2);
    AudioClip out;
    out.sampleRate = 44100; out.channels = 2; out.samples = mix;
    out.name = "demo-mix";
    std::string wavPath = endsWith(outputPath, ".wav") ? outputPath : "demo_audio.wav";
    std::string error;
    if (!saveWavFile(wavPath, out, error)) {
        std::fprintf(stderr, "error: cannot save wav: %s\n", error.c_str());
        return 1;
    }
    AudioOutputStatus probe = probeAudioOutput();
    std::printf("scene: audio demo (chord + filtered noise + positional beep)\n");
    std::printf("mix: %.1f s stereo %d Hz, frames %zu\n", 2.0, 44100, stats.frames);
    std::printf("peak: %.4f rms: %.4f\n", stats.peak, stats.rms);
    std::printf("audio output: %s\n", probe.status.c_str());
    std::printf("wav: %s\n", wavPath.c_str());
    return 0;
}

// Animation demo (v0.7): bouncing cube, spinning cube, orbiting sphere,
// camera on an orbit path; renders t=0 / mid / end frames.
static LoadedScene buildAnimationDemoScene(AnimationSystem& anim) {
    LoadedScene loaded;
    Scene& scene = loaded.scene;
    int cube = scene.addMesh(makeCube(0.9f));
    int sphere = scene.addMesh(makeSphere(0.45f, 40, 28));
    int plane = scene.addMesh(makePlane(40.0f));
    int checker = scene.addTexture(makeCheckerTexture(
        256, 8, {0.82f, 0.84f, 0.82f}, {0.25f, 0.42f, 0.58f}, "anim-checker"));
    Entity ground = scene.createEntity({0, -0.45f, -1.0f});
    MeshRenderer groundMr{plane, {1, 1, 1}, 0.95f, 0.0f};
    groundMr.albedoTextureId = checker;
    groundMr.uvScale = {20.0f, 20.0f};
    scene.registry().add<MeshRenderer>(ground, groundMr);

    int bounce = anim.addClip(makeBounceClip(1.6f, 1.2f));
    int spin = anim.addClip(makeSpinClip(2.4f, 1.0f));
    int orbit = anim.addClip(makeOrbitClip(2.6f, 0.9f, 4.8f));
    int camPath = anim.addClip(makeOrbitClip(7.5f, 2.6f, 9.6f, "camera-path"));

    Entity bouncer = scene.createEntity({-2.0f, 0.0f, -0.8f});
    scene.registry().add<MeshRenderer>(bouncer, {cube, {0.85f, 0.35f, 0.20f}, 0.45f, 0.0f});
    AnimationPlayer bouncePlayer; bouncePlayer.clipId = bounce;
    scene.registry().add<AnimationPlayer>(bouncer, bouncePlayer);
    // Bounce clip drives position absolutely; offset via parent.
    Entity bounceRoot = scene.createEntity({-2.0f, 0.0f, -0.8f});
    scene.setParent(bouncer, bounceRoot);
    if (auto* tr = scene.registry().get<Transform>(bouncer)) tr->position = {0, 0, 0};

    Entity spinner = scene.createEntity({0.2f, 0.6f, -1.2f});
    scene.registry().add<MeshRenderer>(spinner, {cube, {0.20f, 0.45f, 0.90f}, 0.3f, 0.1f});
    AnimationPlayer spinPlayer; spinPlayer.clipId = spin;
    scene.registry().add<AnimationPlayer>(spinner, spinPlayer);

    Entity orbiter = scene.createEntity({0, 0.9f, -0.8f});
    scene.registry().add<MeshRenderer>(orbiter, {sphere, {0.95f, 0.75f, 0.25f}, 0.25f, 0.8f});
    AnimationPlayer orbitPlayer; orbitPlayer.clipId = orbit;
    scene.registry().add<AnimationPlayer>(orbiter, orbitPlayer);
    Entity orbitRoot = scene.createEntity({0, 0, -0.8f});
    scene.setParent(orbiter, orbitRoot);
    if (auto* tr = scene.registry().get<Transform>(orbiter)) tr->position = {2.6f, 0.9f, 0};

    Entity sun = scene.createEntity();
    scene.registry().add<DirectionalLight>(sun, {{-0.55f, -1.0f, -0.35f}, {1, 0.97f, 0.92f}, 1.5f});
    loaded.camera = scene.createEntity({7.5f, 2.6f, 0});
    scene.registry().add<Camera>(loaded.camera, {55.0f, 0.1f, 100.0f, {0, 0.5f, -0.8f}});
    AnimationPlayer camPlayer; camPlayer.clipId = camPath; camPlayer.speed = 0.08f;
    scene.registry().add<AnimationPlayer>(loaded.camera, camPlayer);
    loaded.ok = true;
    return loaded;
}

// Terrain demo (v0.7): procedural heightmap landscape, slope/height
// vertex colors, props resting on terrain height, sun + shadows.
static LoadedScene buildTerrainDemoScene() {
    LoadedScene loaded;
    Scene& scene = loaded.scene;
    Heightmap hm = makeProceduralHeightmap(129, 44.0f, 5.5f, 12, 5);
    Mesh terrainMesh = makeTerrainMesh(hm, 1);
    std::printf("terrain: %dx%d heightmap, heights %.2f..%.2f m, mesh %zu verts %zu tris\n",
                hm.width, hm.depth, hm.minHeight(), hm.maxHeight(),
                terrainMesh.vertices.size(), terrainMesh.triangleCount());
    std::printf("terrain ground height at center: %.2f m\n",
                terrainGroundHeight(hm, {0, 0, 0}));
    Vec3 body{2.0f, hm.sampleHeight(2.0f, -3.0f) - 0.4f, -3.0f};
    float vy = -2.0f;
    bool grounded = resolveTerrainCollision(hm, body, 0.5f, vy);
    std::printf("terrain collision: body pushed to y %.2f grounded %s vy %.2f\n",
                body.y, grounded ? "yes" : "no", vy);
    int terrain = scene.addMesh(std::move(terrainMesh));
    Entity land = scene.createEntity({0, -1.2f, -6.0f});
    scene.registry().add<MeshRenderer>(land, {terrain, {1, 1, 1}, 0.95f, 0.0f});
    int cube = scene.addMesh(makeCube(0.8f));
    int sphere = scene.addMesh(makeSphere(0.45f, 40, 28));
    struct Prop { float x, z; bool ball; Vec3 color; };
    const Prop props[] = {
        {-3.0f, -4.0f, false, {0.85f, 0.35f, 0.20f}},
        {2.0f, -3.0f, true, {0.95f, 0.75f, 0.25f}},
        {4.5f, -7.0f, false, {0.20f, 0.45f, 0.90f}},
        {-5.5f, -8.0f, true, {0.85f, 0.30f, 0.75f}},
    };
    for (const Prop& pr : props) {
        float groundY = hm.sampleHeight(pr.x, pr.z + 6.0f) - 1.2f;
        float r = pr.ball ? 0.45f : 0.4f;
        Entity e = scene.createEntity({pr.x, groundY + r, pr.z});
        scene.registry().add<MeshRenderer>(
            e, {pr.ball ? sphere : cube, pr.color, 0.45f, 0.0f});
    }
    Entity sun = scene.createEntity();
    scene.registry().add<DirectionalLight>(
        sun, {{0.35f, -0.55f, 0.65f}, {1, 0.94f, 0.85f}, 1.9f});
    loaded.camera = scene.createEntity({0, 4.2f, 10.5f});
    scene.registry().add<Camera>(loaded.camera, {55.0f, 0.1f, 200.0f, {0, 0.4f, -6.0f}});
    loaded.ok = true;
    return loaded;
}

static int renderGl(Scene& scene, Entity camera, int width, int height,
                    const std::string& outputPath, const RenderSettings& settings) {
    std::string error;
    auto window = createWindow(WindowBackend::X11,
                               {"TriForge GL", width, height, true}, &error);
    if (!window) {
        std::fprintf(stderr, "error: cannot create X11 window: %s\n", error.c_str());
        std::fprintf(stderr, "hint: run under a display, e.g. xvfb-run ./build/engine_sample --gl ...\n");
        return 1;
    }
    std::vector<Event> events;
    window->pollEvents(events);
    GlRenderer renderer;
    GlRenderResult result = renderer.render(*window, scene, camera, width, height, settings);
    if (!result.ok) {
        std::fprintf(stderr, "error: GL render failed: %s\n", result.error.c_str());
        return 1;
    }
    std::printf("gl vendor: %s\n", result.vendor.c_str());
    std::printf("gl renderer: %s\n", result.renderer.c_str());
    std::printf("gl version: %s\n", result.version.c_str());
    std::printf("glsl version: %s\n", result.glslVersion.c_str());
    std::printf("entities drawn: %zu\n", result.stats.entitiesDrawn);
    std::printf("triangles submitted: %zu\n", result.stats.trianglesSubmitted);
    std::printf("triangles drawn: %zu\n", result.stats.trianglesDrawn);
    std::printf("shadow map: %s\n", result.stats.shadowMapRendered ? "yes" : "no");
    std::printf("particles drawn: %zu\n", result.stats.particlesDrawn);
    std::printf("post: %s hdr target: %s\n", result.stats.postApplied ? "yes" : "no",
                result.stats.hdrTarget ? "yes" : "no");
    GlCacheStats cache = renderer.cacheStats();
    std::printf("gpu cache: %zu meshes (%zu uploads, %zu hits), %zu textures (%zu uploads, %zu hits)\n",
                cache.meshesCached, cache.meshUploads, cache.meshHits,
                cache.texturesCached, cache.textureUploads, cache.textureHits);
    std::printf("render time ms: %.3f\n", result.stats.milliseconds);
    if (!result.image.savePPM(outputPath)) {
        std::fprintf(stderr, "failed to write %s\n", outputPath.c_str());
        return 1;
    }
    std::printf("image: %dx%d -> %s\n", width, height, outputPath.c_str());
    return 0;
}

static int renderSoftware(Scene& scene, Entity camera, int width, int height,
                          const std::string& outputPath,
                          const RenderSettings& settings) {
    SoftwareRenderer renderer;
    RenderStats stats;
    Image img = renderer.render(scene, camera, width, height, &stats, settings);
    if (!img.savePPM(outputPath)) {
        std::fprintf(stderr, "failed to write %s\n", outputPath.c_str());
        return 1;
    }
    std::printf("entities drawn: %zu\n", stats.entitiesDrawn);
    std::printf("triangles submitted: %zu\n", stats.trianglesSubmitted);
    std::printf("triangles drawn: %zu\n", stats.trianglesDrawn);
    std::printf("shadow map: %s\n", stats.shadowMapRendered ? "yes" : "no");
    std::printf("particles drawn: %zu\n", stats.particlesDrawn);
    std::printf("post: %s hdr target: %s\n", stats.postApplied ? "yes" : "no",
                stats.hdrTarget ? "yes" : "no");
    std::printf("render time ms: %.3f\n", stats.milliseconds);
    std::printf("image: %dx%d -> %s\n", width, height, outputPath.c_str());
    return 0;
}

// Post demo (v0.9): emissive orbs over a dark ground; bloom/FXAA/
// vignette/grading are enabled by the caller so the HDR glow is visible.
static LoadedScene buildPostDemoScene() {
    LoadedScene loaded;
    Scene& scene = loaded.scene;
    int sphere = scene.addMesh(makeSphere(0.55f, 48, 32));
    int cube = scene.addMesh(makeCube(1.0f));
    int plane = scene.addMesh(makePlane(18.0f));
    Entity ground = scene.createEntity({0, -0.85f, -1.0f});
    scene.registry().add<MeshRenderer>(ground, {plane, {0.16f, 0.18f, 0.24f}, 0.9f, 0.0f});
    struct Orb { Vec3 pos; Vec3 emissive; float intensity; };
    const Orb orbs[] = {
        {{-2.3f, 0.1f, 0}, {1.0f, 0.42f, 0.08f}, 3.2f},  // orange
        {{0.0f, 0.55f, -0.6f}, {0.10f, 0.75f, 1.0f}, 3.0f}, // cyan
        {{2.3f, 0.1f, 0}, {1.0f, 0.15f, 0.85f}, 2.8f},   // magenta
    };
    for (const Orb& o : orbs) {
        Entity e = scene.createEntity(o.pos);
        MeshRenderer mr{sphere, {0.05f, 0.05f, 0.05f}, 0.35f, 0.0f};
        mr.emissive = o.emissive;
        mr.emissiveIntensity = o.intensity;
        scene.registry().add<MeshRenderer>(e, mr);
        Entity glow = scene.createEntity(o.pos);
        scene.registry().add<PointLight>(glow, {o.emissive, 1.6f, 9.0f});
    }
    Entity box = scene.createEntity({0, -0.25f, 1.4f});
    if (auto* t = scene.registry().get<Transform>(box))
        t->rotation = Quaternion::axisAngle({0, 1, 0}, radians(28.0f));
    scene.registry().add<MeshRenderer>(box, {cube, {0.55f, 0.58f, 0.65f}, 0.35f, 0.6f});
    Entity sun = scene.createEntity();
    scene.registry().add<DirectionalLight>(
        sun, {{-0.5f, -1.0f, -0.35f}, {0.75f, 0.82f, 1.0f}, 0.55f});
    loaded.camera = scene.createEntity({0, 1.7f, 7.6f});
    scene.registry().add<Camera>(loaded.camera, {55.0f, 0.1f, 100.0f, {0, 0.1f, 0}});
    loaded.ok = true;
    return loaded;
}

// Full contract v2 demo (v0.9): load samples/full-v2.tfscene.json and
// actually simulate every system it declares for 2 s fixed-step —
// physics, particles, animation, script — plus an offline audio mix,
// then render with bloom so the emissive orb glows.
static int runV2Demo(bool useGl, const std::string& outputPath,
                     const RenderSettings& settings) {
    SceneLoadResult result = loadSceneFile("samples/full-v2.tfscene.json");
    for (const auto& w : result.warnings) std::printf("warning: %s\n", w.c_str());
    for (const auto& e : result.errors) std::fprintf(stderr, "error: %s\n", e.c_str());
    if (!result.ok || !result.cameraFound) {
        std::fprintf(stderr, "error: full-v2 sample failed to load "
                             "(run from the engine directory)\n");
        return 1;
    }
    std::printf("scene: %s (contract v2 full sample)\n", result.name.c_str());
    std::printf("entities: %zu lights: %zu physics: %zu particles: %zu "
                "terrain: %zu audio: %zu animation: %zu script: %zu\n",
                result.entityCount, result.lightCount, result.physicsBodyCount,
                result.particleEmitterCount, result.terrainCount,
                result.audioSourceCount, result.animationCount,
                result.scriptCount);
    PhysicsWorld world;
    ParticleSystem particles;
    ScriptSystem scripts;
    std::vector<std::string> log;
    const float dt = 1.0f / 60.0f;
    ScriptStats scriptStats;
    for (int i = 0; i < 120; ++i) {
        world.step(result.scene, dt);
        result.animations.update(result.scene, dt);
        ScriptHost host;
        host.particles = &particles;
        host.audio = &result.audio;
        host.dt = dt;
        host.time = i * dt;
        host.log = &log;
        scriptStats = scripts.update(result.scene, host);
        particles.update(result.scene, dt);
    }
    std::vector<float> mix = result.audio.mixScene(result.scene, 1.0);
    AudioStats audioStats = measureAudio(mix, 2);
    std::printf("simulated 2.0 s: particles alive %zu spawned %zu, "
                "script errors %zu, audio mix peak %.3f rms %.3f\n",
                particles.aliveCount(), particles.totalSpawned(),
                scriptStats.errors, audioStats.peak, audioStats.rms);
    for (const std::string& line : log) std::printf("script: %s\n", line.c_str());
    RenderSettings rs = settings;
    rs.particles = &particles;
    if (!rs.postEnabled()) {
        rs.bloom = true;
        rs.fxaa = true;
        rs.vignette = 0.3f;
    }
    if (useGl) return renderGl(result.scene, result.camera, 640, 480, outputPath, rs);
    return renderSoftware(result.scene, result.camera, 640, 480, outputPath, rs);
}

static KeyCode keyFromChar(char c) {
    if (c >= 'a' && c <= 'z') c = static_cast<char>(c - 'a' + 'A');
    if (c >= 'A' && c <= 'Z')
        return static_cast<KeyCode>(static_cast<int>(KeyCode::A) + (c - 'A'));
    return KeyCode::Unknown;
}


// Script demo (v0.8): entities driven entirely by embedded scripts —
// a spinning/bobbing cube, an orbiter that spawns a child and bursts
// particles, simulated 2 s at fixed step before rendering.
static int runScriptDemo(bool useGl, const std::string& outputPath,
                         const RenderSettings& settings) {
    Scene scene;
    int cube = scene.addMesh(makeCube(1.1f));
    int sphere = scene.addMesh(makeSphere(0.45f, 40, 28));
    int plane = scene.addMesh(makePlane(16.0f));
    Entity ground = scene.createEntity({0, -1.2f, 0});
    scene.registry().add<MeshRenderer>(ground, {plane, {0.35f, 0.55f, 0.35f}, 0.9f, 0.0f});
    Entity spinner = scene.createEntity({-1.6f, 0.2f, 0});
    scene.registry().add<MeshRenderer>(spinner, {cube, {0.85f, 0.35f, 0.20f}, 0.4f, 0.0f});
    ScriptComponent spin;
    spin.name = "spinner";
    spin.source =
        "let t = 0;\n"
        "fn onStart() { print(\"spinner started\"); }\n"
        "fn onUpdate(dt) { t += dt; rotateY(120 * dt);"
        " setPos(-1.6, 0.2 + 0.5 * sin(t * 3.0), 0); }\n";
    scene.registry().add<ScriptComponent>(spinner, spin);
    Entity orbiter = scene.createEntity({1.6f, 0.4f, 0});
    scene.registry().add<MeshRenderer>(orbiter, {sphere, {0.20f, 0.45f, 0.90f}, 0.25f, 0.0f});
    ScriptComponent orbit;
    orbit.name = "orbiter";
    orbit.source =
        "let t = 0; let bursted = 0;\n"
        "fn onUpdate(dt) { t += dt;"
        " setPos(1.6 + 1.2 * cos(t * 2.0), 0.4 + 0.4 * sin(t * 4.0),"
        "        1.2 * sin(t * 2.0));"
        " if (t > 1.0 && bursted == 0) { bursted = 1; burst(60);"
        "   playSound(880, 0.15); print(\"orbiter burst at t=\" + str(t)); } }\n";
    scene.registry().add<ScriptComponent>(orbiter, orbit);
    Entity sun = scene.createEntity();
    scene.registry().add<DirectionalLight>(sun, {{-0.5f, -1.0f, -0.35f}, {1, 0.97f, 0.92f}, 1.5f});
    Entity camera = scene.createEntity({0, 2.0f, 7.5f});
    scene.registry().add<Camera>(camera, {55.0f, 0.1f, 100.0f, {0, 0, 0}});

    ParticleSystem particles;
    AudioEngine audio;
    ScriptSystem scripts;
    std::vector<std::string> log;
    ScriptStats stats;
    for (int i = 0; i < 120; ++i) {
        ScriptHost host;
        host.particles = &particles;
        host.audio = &audio;
        host.dt = 1.0f / 60.0f;
        host.time = static_cast<float>(i) / 60.0f;
        host.log = &log;
        stats = scripts.update(scene, host);
        particles.update(scene, 1.0f / 60.0f);
    }
    std::printf("scene: script demo (2 s simulated, scripts drive motion)\n");
    for (const std::string& line : log) std::printf("script log: %s\n", line.c_str());
    std::printf("scripts run: %zu callbacks: %zu errors: %zu sounds: %zu\n",
                stats.scriptsRun, stats.callbacksRun, stats.errors, stats.soundsPlayed);
    std::printf("particles alive: %zu spawned: %zu\n",
                particles.aliveCount(), particles.totalSpawned());
    RenderSettings rs = settings;
    rs.particles = &particles;
    if (useGl) return renderGl(scene, camera, 640, 480, outputPath, rs);
    return renderSoftware(scene, camera, 640, 480, outputPath, rs);
}

// Game demo (v0.8): deterministic scripted steering collects orbs;
// saves start + final frames with HUD.
static int runGameDemo(const std::string& outputPath) {
    OrbCollectorGame game(42);
    std::string stem = outputPath;
    if (endsWith(stem, ".ppm")) stem = stem.substr(0, stem.size() - 4);
    Image startFrame = game.render(640, 480);
    startFrame.savePPM(stem + "_game_start.ppm");
    GameInput start; start.start = true;
    game.update(1.0f / 60.0f, start);
    int steps = 0;
    while (game.state() == GameState::Playing && steps < 60 * 60) {
        Vec3 p = game.playerPosition();
        Vec3 best{}; float bestD = 1e30f; bool found = false;
        for (int i = 0; i < game.totalOrbs(); ++i) {
            if (game.orbCollected(i)) continue;
            Vec3 o = game.orbPosition(i);
            float d = (o - p).length();
            if (d < bestD) { bestD = d; best = o; found = true; }
        }
        if (!found) break;
        Vec3 dir = best - p; dir.y = 0;
        if (dir.length() > 0.001f) dir = dir.normalized();
        GameInput in; in.moveX = dir.x; in.moveZ = -dir.z;
        game.update(1.0f / 60.0f, in);
        ++steps;
    }
    Image finalFrame = game.render(640, 480);
    finalFrame.savePPM(outputPath);
    std::printf("scene: Orb Collector sample game (scripted steering)\n");
    std::printf("game state: %s score: %d/%d steps: %d time left: %.1f\n",
                game.state() == GameState::Won ? "won" :
                game.state() == GameState::Lost ? "lost" : "playing",
                game.score(), game.totalOrbs(), steps, game.timeLeft());
    std::printf("sounds played: %zu particles spawned: %zu\n",
                game.soundsPlayed(), game.particles().totalSpawned());
    std::printf("triangles drawn: %zu draw calls: %zu culled: %zu entities %zu tris\n",
                game.lastRenderStats().trianglesDrawn,
                game.lastRenderStats().drawCalls,
                game.lastRenderStats().entitiesCulled,
                game.lastRenderStats().trianglesCulled);
    std::printf("image: 640x480 -> %s (start frame %s)\n", outputPath.c_str(),
                (stem + "_game_start.ppm").c_str());
    return game.state() == GameState::Won ? 0 : 1;
}

// Playable Orb Collector in a native window: GL renders the scene to a
// texture, HUD is composited on the readback, presentImage blits it.
static int runPlayGame(int maxFrames, bool fixedDt, char injectKey) {
    std::string error;
    auto window = createWindow(WindowBackend::X11,
                               {"TriForge - Orb Collector", 960, 540, true}, &error);
    if (!window) {
        std::fprintf(stderr, "error: cannot create X11 window: %s\n", error.c_str());
        std::fprintf(stderr, "hint: run under a display, e.g. xvfb-run ./build/engine_sample --play-game --frames 120\n");
        return 1;
    }
    OrbCollectorGame game(42);
    GlRenderer gl;
    InputSystem input;
    std::vector<Event> events;
    window->pollEvents(events);
    const int width = 960, height = 540;
    int frames = 0;
    double elapsed = 0;
    auto last = std::chrono::steady_clock::now();
    std::printf("play-game: WASD move, Space jump, Enter start/restart, Esc exits\n");
    while (maxFrames == 0 || frames < maxFrames) {
        auto now = std::chrono::steady_clock::now();
        double frameDt = fixedDt ? 1.0 / 60.0
            : std::chrono::duration<double>(now - last).count();
        last = now;
        if (frameDt > 0.25) frameDt = 0.25;
        input.beginFrame();
        events.clear();
        window->pollEvents(events);
        for (const Event& e : events) input.handleEvent(e);
        if (injectKey && frames == 0) {
            Event down; down.type = EventType::KeyDown; down.key = keyFromChar(injectKey);
            input.handleEvent(down);
            Event enter; enter.type = EventType::KeyDown; enter.key = KeyCode::Enter;
            input.handleEvent(enter);
        }
        if (input.closeRequested() || input.keyPressed(KeyCode::Escape)) break;
        GameInput gi;
        gi.moveX = input.axis(Action::MoveRight, Action::MoveLeft);
        gi.moveZ = input.axis(Action::MoveForward, Action::MoveBack);
        gi.jump = input.actionDown(Action::Jump);
        gi.start = input.keyPressed(KeyCode::Enter);
        game.update(static_cast<float>(frameDt), gi);
        RenderSettings rs;
        rs.particles = &game.particles();
        GlTextureResult tex = gl.renderToTexture(*window, game.scene(),
                                                 game.camera(), width, height, rs);
        if (!tex.ok) {
            std::fprintf(stderr, "error: GL render failed: %s\n", tex.error.c_str());
            return 1;
        }
        std::vector<std::uint8_t> rgba;
        std::string rerr;
        if (!gl.readTexturePixels(*window, tex.textureId, width, height, rgba, &rerr)) {
            std::fprintf(stderr, "error: readback failed: %s\n", rerr.c_str());
            return 1;
        }
        Image frame(width, height);
        for (int y = 0; y < height; ++y) {
            int srcY = tex.flipY ? (height - 1 - y) : y;
            for (int x = 0; x < width; ++x) {
                const std::uint8_t* px = &rgba[(static_cast<std::size_t>(srcY) * width + x) * 4];
                frame.at(x, y) = {px[0] / 255.0f, px[1] / 255.0f, px[2] / 255.0f};
            }
        }
        game.drawHudOverlay(frame);
        std::string perr;
        if (!gl.presentImage(*window, frame, &perr)) {
            std::fprintf(stderr, "error: present failed: %s\n", perr.c_str());
            return 1;
        }
        ++frames;
        elapsed += frameDt;
    }
    std::printf("frames presented: %d\n", frames);
    std::printf("game state: %s score: %d/%d sounds: %zu\n",
                game.state() == GameState::Playing ? "playing" :
                game.state() == GameState::Won ? "won" :
                game.state() == GameState::Lost ? "lost" : "start",
                game.score(), game.totalOrbs(), game.soundsPlayed());
    if (elapsed > 0) std::printf("average fps: %.1f\n", frames / elapsed);
    return 0;
}

int main(int argc, char** argv) {
    // Usage: engine_sample [--gl] [scene.tfscene.json|model.gltf] [output.ppm]
    //        engine_sample --demo-materials [--gl] [output.ppm]
    //        engine_sample --play [scene...] [--frames N] [--orbit]
    //                      [--inject-key W] [--fixed-dt]
    //        shading: [--shading pbr|lambert] [--no-shadows] [--exposure X]
    const int width = 640;
    const int height = 480;
    std::string scenePath, gltfPath, outputPath = "output.ppm";
    bool useGl = false, play = false, demo = false, orbit = false, fixedDt = false;
    bool demoPhysics = false, demoParticles = false;
    bool demoAudio = false, demoAnimation = false, demoTerrain = false;
    bool demoScript = false, demoGame = false, playGame = false;
    bool demoPost = false, demoV2 = false;
    int maxFrames = 0;
    char injectKey = 0;
    RenderSettings settings;
    for (int i = 1; i < argc; ++i) {
        std::string arg = argv[i];
        auto next = [&](const char* what) -> const char* {
            if (i + 1 >= argc) {
                std::fprintf(stderr, "error: %s needs a value\n", what);
                std::exit(2);
            }
            return argv[++i];
        };
        if (arg == "--gl") useGl = true;
        else if (arg == "--play") play = true;
        else if (arg == "--demo-materials") demo = true;
        else if (arg == "--demo-physics") demoPhysics = true;
        else if (arg == "--demo-particles") demoParticles = true;
        else if (arg == "--demo-audio") demoAudio = true;
        else if (arg == "--demo-animation") demoAnimation = true;
        else if (arg == "--demo-terrain") demoTerrain = true;
        else if (arg == "--demo-script") demoScript = true;
        else if (arg == "--demo-game") demoGame = true;
        else if (arg == "--play-game") playGame = true;
        else if (arg == "--demo-post") demoPost = true;
        else if (arg == "--demo-v2") demoV2 = true;
        else if (arg == "--bloom") settings.bloom = true;
        else if (arg == "--fxaa") settings.fxaa = true;
        else if (arg == "--bloom-threshold") settings.bloomThreshold = static_cast<float>(std::atof(next("--bloom-threshold")));
        else if (arg == "--bloom-intensity") settings.bloomIntensity = static_cast<float>(std::atof(next("--bloom-intensity")));
        else if (arg == "--vignette") settings.vignette = static_cast<float>(std::atof(next("--vignette")));
        else if (arg == "--saturation") settings.saturation = static_cast<float>(std::atof(next("--saturation")));
        else if (arg == "--contrast") settings.contrast = static_cast<float>(std::atof(next("--contrast")));
        else if (arg == "--orbit") orbit = true;
        else if (arg == "--fixed-dt") fixedDt = true;
        else if (arg == "--frames") maxFrames = std::atoi(next("--frames"));
        else if (arg == "--inject-key") injectKey = next("--inject-key")[0];
        else if (arg == "--no-shadows") settings.shadows = false;
        else if (arg == "--exposure") settings.exposure = static_cast<float>(std::atof(next("--exposure")));
        else if (arg == "--shading") {
            std::string mode = next("--shading");
            if (mode == "lambert") settings.shading = ShadingModel::Lambert;
            else if (mode == "pbr") settings.shading = ShadingModel::Pbr;
            else { std::fprintf(stderr, "error: unknown shading '%s'\n", mode.c_str()); return 2; }
        }
        else if (endsWith(arg, ".tfscene.json")) scenePath = arg;
        else if (endsWith(arg, ".gltf")) gltfPath = arg;
        else outputPath = arg;
    }

    if (demoAudio) return runAudioDemo(outputPath);
    if (demoV2) return runV2Demo(useGl, outputPath, settings);
    if (demoScript) return runScriptDemo(useGl, outputPath, settings);
    if (demoGame) return runGameDemo(outputPath);
    if (playGame) return runPlayGame(maxFrames, fixedDt, injectKey);
    LoadedScene loaded;
    ParticleSystem particleSystem;
    AnimationSystem animationSystem;
    if (demoTerrain) {
        loaded = buildTerrainDemoScene();
        std::printf("scene: terrain demo (procedural heightmap, vertex colors)\n");
    } else if (demoAnimation) {
        loaded = buildAnimationDemoScene(animationSystem);
        std::printf("scene: animation demo (bounce + spin + orbit + camera path)\n");
    } else if (demoPhysics) {
        std::vector<Entity> bodies;
        loaded = buildPhysicsDemoScene(bodies);
        PhysicsWorld world;
        PhysicsStats stats;
        for (int i = 0; i < 180; ++i) stats = world.step(loaded.scene, 1.0f / 60.0f);
        std::printf("scene: physics demo (3 s fixed-step simulation)\n");
        std::printf("physics: %zu bodies, %zu contacts in last step, %zu substeps\n",
                    stats.bodies, stats.contacts, stats.substeps);
        for (Entity e : bodies) {
            const Transform* tr = loaded.scene.registry().get<Transform>(e);
            const RigidBody* rb = loaded.scene.registry().get<RigidBody>(e);
            if (tr && rb)
                std::printf("body %u settled at %.2f %.2f %.2f speed %.3f sleeping %s\n",
                            e, tr->position.x, tr->position.y, tr->position.z,
                            rb->velocity.length(), rb->sleeping ? "yes" : "no");
        }
    } else if (demoParticles) {
        loaded = buildParticleDemoScene();
        for (int i = 0; i < 90; ++i)
            particleSystem.update(loaded.scene, 1.0f / 60.0f);
        settings.particles = &particleSystem;
        std::printf("scene: particle demo (fountain + sparks, 1.5 s simulated)\n");
        std::printf("particles alive: %zu spawned: %zu\n",
                    particleSystem.aliveCount(), particleSystem.totalSpawned());
    } else if (demoPost) {
        loaded = buildPostDemoScene();
        if (!settings.postEnabled()) {
            settings.bloom = true;
            settings.fxaa = true;
            settings.vignette = 0.35f;
            settings.saturation = 1.15f;
        }
        std::printf("scene: post demo (emissive orbs, bloom + FXAA + vignette)\n");
    } else if (demo) {
        loaded = buildDemoScene();
        std::printf("scene: PBR + texture demo (checker ground, gradient cube, spheres, sun)\n");
    } else if (!gltfPath.empty()) {
        Scene& scene = loaded.scene;
        int planeMesh = scene.addMesh(makePlane(14.0f));
        Entity ground = scene.createEntity({0, -0.8f, 0});
        scene.registry().add<MeshRenderer>(ground, {planeMesh, {0.35f, 0.55f, 0.35f}, 0.9f, 0.0f});
        GltfLoadResult gltf = loadGltfFile(gltfPath, scene);
        for (const auto& w : gltf.warnings) std::printf("warning: %s\n", w.c_str());
        for (const auto& e : gltf.errors) std::fprintf(stderr, "error: %s\n", e.c_str());
        std::printf("gltf: %s\n", gltfPath.c_str());
        std::printf("meshes: %zu entities: %zu triangles: %zu warnings: %zu\n",
                    gltf.meshCount, gltf.entityCount, gltf.triangleCount,
                    gltf.warnings.size());
        if (!gltf.ok) return 1;
        Entity sun = scene.createEntity();
        scene.registry().add<DirectionalLight>(sun, {{-0.5f, -1.0f, -0.35f}, {1, 0.97f, 0.92f}, 1.4f});
        loaded.camera = scene.createEntity({0, 2.2f, 6.5f});
        scene.registry().add<Camera>(loaded.camera, {58.0f, 0.1f, 100.0f, {0, 0, 0}});
        loaded.ok = true;
    } else if (!scenePath.empty()) {
        SceneLoadResult result = loadSceneFile(scenePath);
        for (const auto& w : result.warnings) std::printf("warning: %s\n", w.c_str());
        for (const auto& e : result.errors) std::fprintf(stderr, "error: %s\n", e.c_str());
        std::printf("scene: %s (%s)\n", result.name.c_str(), scenePath.c_str());
        std::printf("entities: %zu\n", result.entityCount);
        std::printf("camera found: %s\n", result.cameraFound ? "yes" : "no");
        std::printf("lights: %zu\n", result.lightCount);
        std::printf("warnings: %zu\n", result.warnings.size());
        if (!result.ok || !result.cameraFound) return 1;
        loaded.scene = std::move(result.scene);
        loaded.camera = result.camera;
        loaded.ok = true;
    } else {
        loaded = buildBuiltinScene();
        auto vulkan = rhi::createDevice(rhi::Backend::Vulkan);
        std::printf("RHI vulkan: %s\n", vulkan->capabilities().status.c_str());
        std::printf("platform: %s\n", platformCapabilities().status.c_str());
        VulkanProbeResult probe = probeVulkan();
        std::printf("vulkan devices: %zu (%s)\n", probe.devices.size(),
                    probe.deviceStatus.c_str());
    }
    if (!loaded.ok) return 1;

    if (demoAnimation && !play) {
        std::string stem = outputPath;
        if (endsWith(stem, ".ppm")) stem = stem.substr(0, stem.size() - 4);
        const float times[3] = {0.0f, 0.6f, 1.2f};
        float simulated = 0.0f;
        for (int frame = 0; frame < 3; ++frame) {
            float target = times[frame];
            while (simulated < target - 1e-6f) {
                float step = std::min(1.0f / 60.0f, target - simulated);
                animationSystem.update(loaded.scene, step);
                simulated += step;
            }
            std::string framePath = stem + "_anim_" + std::to_string(frame) + ".ppm";
            std::printf("animation frame %d at t=%.2f s\n", frame, target);
            int rc = useGl ? renderGl(loaded.scene, loaded.camera, width, height,
                                      framePath, settings)
                           : renderSoftware(loaded.scene, loaded.camera, width,
                                            height, framePath, settings);
            if (rc != 0) return rc;
        }
        return 0;
    }
    if (play) {
        std::string error;
        auto window = createWindow(WindowBackend::X11,
                                   {"TriForge Play", 960, 540, true}, &error);
        if (!window) {
            std::fprintf(stderr, "error: cannot create X11 window: %s\n", error.c_str());
            std::fprintf(stderr, "hint: run under a display, e.g. xvfb-run ./build/engine_sample --play --frames 120\n");
            return 1;
        }
        PlayOptions options;
        options.maxFrames = maxFrames;
        options.orbitCamera = orbit;
        options.settings = settings;
        options.reportEveryFrames = 60;
        if (fixedDt) options.fixedFrameDt = 1.0 / 60.0;
        if (injectKey) {
            Event down;
            down.type = EventType::KeyDown;
            down.key = keyFromChar(injectKey);
            options.syntheticEvents.push_back({0, down});
        }
        std::printf("play: WASD move, right-mouse drag look, Esc exits%s\n",
                    maxFrames > 0 ? " (frame-limited run)" : "");
        PlayResult result = runPlayLoop(*window, loaded.scene, loaded.camera, options);
        if (!result.ok) {
            std::fprintf(stderr, "error: play loop failed: %s\n", result.error.c_str());
            return 1;
        }
        std::printf("gl renderer: %s\n", result.renderer.c_str());
        std::printf("frames presented: %d\n", result.framesPresented);
        std::printf("update steps: %d\n", result.updateSteps);
        std::printf("elapsed s: %.3f\n", result.elapsedSeconds);
        std::printf("average fps: %.1f\n", result.averageFps);
        std::printf("average frame ms: %.2f\n", result.averageFrameMs);
        std::printf("first frame ms: %.2f (context/shader setup)\n", result.firstFrameMs);
        std::printf("steady fps after first frame: %.1f\n", result.steadyFps);
        std::printf("camera start: %.2f %.2f %.2f\n", result.cameraStart.x,
                    result.cameraStart.y, result.cameraStart.z);
        std::printf("camera end: %.2f %.2f %.2f\n", result.cameraEnd.x,
                    result.cameraEnd.y, result.cameraEnd.z);
        return 0;
    }

    if (useGl)
        return renderGl(loaded.scene, loaded.camera, width, height, outputPath, settings);
    return renderSoftware(loaded.scene, loaded.camera, width, height, outputPath,
                          settings);
}
