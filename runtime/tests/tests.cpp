#include "engine/Animation.h"
#include "engine/Game.h"
#include "engine/Hud.h"
#include "engine/Script.h"
#include "engine/Audio.h"
#include "engine/CameraController.h"
#include "engine/FrameLoop.h"
#include "engine/GlRenderer.h"
#include "engine/GltfLoader.h"
#include "engine/Input.h"
#include "engine/Platform.h"
#include "engine/Particles.h"
#include "engine/Physics.h"
#include "engine/PlayLoop.h"
#include "engine/RendererHost.h"
#include "engine/RHI.h"
#include "engine/VulkanProbe.h"
#include "engine/Renderer.h"
#include "engine/Scene.h"
#include "engine/SceneLoader.h"
#include "engine/Terrain.h"
#include "engine/Texture.h"
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstdio>
#include <filesystem>
#if defined(ENGINE_HAS_X11)
// X11's KeyCode typedef clashes with engine::KeyCode under using-namespace.
#define KeyCode X11KeyCode
#include <X11/Xlib.h>
#undef KeyCode
#include <X11/keysym.h>
#include <unistd.h>
#endif
#include <fstream>

using namespace engine;

static int g_passed = 0;
static int g_failed = 0;
#define CHECK(cond, name)                                                     \
    do {                                                                      \
        if (cond) { ++g_passed; }                                             \
        else { ++g_failed; std::printf("FAIL: %s (line %d)\n", name, __LINE__); } \
    } while (0)
static bool near(float a, float b, float eps = 1e-4f) { return std::fabs(a - b) <= eps; }
static bool nearVec(Vec3 a, Vec3 b, float eps = 1e-4f) {
    return near(a.x, b.x, eps) && near(a.y, b.y, eps) && near(a.z, b.z, eps);
}

static void testMath() {
    CHECK(nearVec(Vec3{1, 2, 3} + Vec3{4, 5, 6}, {5, 7, 9}), "vec3 add");
    CHECK(near(Vec3{1, 0, 0}.cross({0, 1, 0}).z, 1.0f), "vec3 cross");
    CHECK(near(Vec3{3, 4, 0}.length(), 5.0f), "vec3 length");
    CHECK(near(Vec2{3, 4}.length(), 5.0f), "vec2 length");
    CHECK(near(Vec4{1, 2, 3, 4}.dot({1, 1, 1, 1}), 10.0f), "vec4 dot");

    Mat4 t = Mat4::translation({10, 0, 0});
    CHECK(nearVec(t.transformPoint({1, 2, 3}), {11, 2, 3}), "translation");
    Mat4 s = Mat4::scaling({2, 3, 4});
    CHECK(nearVec((t * s).transformPoint({1, 1, 1}), {12, 3, 4}), "compose scale then translate");
    CHECK(nearVec(t.inverse().transformPoint({11, 2, 3}), {1, 2, 3}), "inverse translation");
    Mat4 m = Mat4::translation({1, 2, 3}) *
             Mat4::rotation(Quaternion::axisAngle({0, 1, 0}, radians(40))) *
             Mat4::scaling({2, 2, 2});
    Mat4 shouldBeI = m * m.inverse();
    CHECK(near(shouldBeI.at(0, 0), 1, 1e-3f) && near(shouldBeI.at(1, 1), 1, 1e-3f) &&
          near(shouldBeI.at(0, 3), 0, 1e-3f), "M * inverse(M) = I");
    CHECK(near(m.transposed().at(0, 1), m.at(1, 0)), "transpose");

    Quaternion yaw90 = Quaternion::axisAngle({0, 1, 0}, radians(90));
    CHECK(nearVec(yaw90.rotate({1, 0, 0}), {0, 0, -1}, 1e-5f), "quaternion yaw");
    CHECK(nearVec(Mat4::rotation(yaw90).transformDirection({1, 0, 0}), {0, 0, -1}, 1e-5f),
          "rotation matrix matches quaternion");

    Mat4 proj = Mat4::perspective(radians(60), 1.0f, 0.1f, 100.0f);
    Vec4 clipNear = proj * Vec4({0, 0, -0.1f}, 1.0f);
    Vec4 clipFar = proj * Vec4({0, 0, -100.0f}, 1.0f);
    CHECK(near(clipNear.z / clipNear.w, -1.0f, 1e-3f), "perspective near -> NDC -1");
    CHECK(near(clipFar.z / clipFar.w, 1.0f, 1e-3f), "perspective far -> NDC +1");

    Mat4 view = Mat4::lookAt({0, 0, 5}, {0, 0, 0}, {0, 1, 0});
    CHECK(nearVec(view.transformPoint({0, 0, 0}), {0, 0, -5}), "lookAt origin in front");
    CHECK(nearVec(view.transformPoint({0, 0, 5}), {0, 0, 0}), "lookAt eye at origin");
}

static void testECS() {
    Registry reg;
    Entity a = reg.create();
    Entity b = reg.create();
    CHECK(a != b && reg.entityCount() == 2, "ecs create");
    reg.add<Transform>(a, Transform{{1, 0, 0}, {}, {1, 1, 1}, kInvalidEntity});
    reg.add<MeshRenderer>(a, {0, {1, 0, 0}});
    reg.add<Transform>(b);
    CHECK(reg.has<Transform>(a) && reg.has<MeshRenderer>(a), "ecs has");
    CHECK(!reg.has<MeshRenderer>(b), "ecs missing component");
    CHECK(reg.get<Transform>(a)->position.x == 1.0f, "ecs get");
    CHECK(reg.count<Transform>() == 2 && reg.count<MeshRenderer>() == 1, "ecs count");

    int seen = 0;
    reg.each<Transform>([&](Entity, Transform&) { ++seen; });
    CHECK(seen == 2, "ecs iterate");

    CHECK(reg.remove<MeshRenderer>(a), "ecs remove returns true");
    CHECK(!reg.has<MeshRenderer>(a), "ecs removed");
    CHECK(!reg.remove<MeshRenderer>(a), "ecs remove missing returns false");

    reg.destroy(a);
    CHECK(!reg.alive(a) && reg.entityCount() == 1, "ecs destroy");
    CHECK(!reg.has<Transform>(a), "ecs destroy removes components");
}

static void testHierarchy() {
    Scene scene;
    Entity parent = scene.createEntity({10, 0, 0});
    Entity child = scene.createEntity({0, 2, 0});
    scene.setParent(child, parent);
    Vec3 worldPos = scene.worldMatrix(child).transformPoint({0, 0, 0});
    CHECK(nearVec(worldPos, {10, 2, 0}), "hierarchy translated parent");

    if (auto* t = scene.registry().get<Transform>(parent))
        t->rotation = Quaternion::axisAngle({0, 1, 0}, radians(90));
    // Child offset (0,2,0) is on the rotation axis: unchanged.
    CHECK(nearVec(scene.worldMatrix(child).transformPoint({0, 0, 0}), {10, 2, 0}, 1e-4f),
          "hierarchy rotated parent, axial child");
    Entity side = scene.createEntity({1, 0, 0});
    scene.setParent(side, parent);
    // (1,0,0) rotated +90 yaw -> (0,0,-1), plus parent at (10,0,0).
    CHECK(nearVec(scene.worldMatrix(side).transformPoint({0, 0, 0}), {10, 0, -1}, 1e-4f),
          "hierarchy rotated parent, side child");
}

static Scene makeSampleScene(Entity& cameraOut) {
    Scene scene;
    int cube = scene.addMesh(makeCube(1.6f));
    int plane = scene.addMesh(makePlane(14.0f));
    Entity ground = scene.createEntity({0, -0.8f, 0});
    scene.registry().add<MeshRenderer>(ground, {plane, {0.35f, 0.55f, 0.35f}});
    Entity box = scene.createEntity({0, 0.1f, 0});
    if (auto* t = scene.registry().get<Transform>(box))
        t->rotation = Quaternion::axisAngle({0, 1, 0}, radians(32)) *
                      Quaternion::axisAngle({1, 0, 0}, radians(14));
    scene.registry().add<MeshRenderer>(box, {cube, {0.85f, 0.35f, 0.20f}});
    Entity sun = scene.createEntity();
    scene.registry().add<DirectionalLight>(sun, {{-0.5f, -1, -0.35f}, {1, 1, 1}, 1.0f});
    cameraOut = scene.createEntity({0, 2.2f, 6.5f});
    scene.registry().add<Camera>(cameraOut, {58.0f, 0.1f, 100.0f, {0, 0, 0}});
    return scene;
}

static void testRenderer() {
    Entity camera;
    Scene scene = makeSampleScene(camera);
    SoftwareRenderer renderer;
    RenderStats stats;
    Image img = renderer.render(scene, camera, 320, 240, &stats);
    CHECK(img.width == 320 && img.height == 240, "render size");
    CHECK(stats.trianglesSubmitted == 14, "render triangles submitted (cube 12 + plane 2)");
    CHECK(stats.trianglesDrawn > 0 && stats.trianglesDrawn < stats.trianglesSubmitted,
          "render backfaces culled");

    Vec3 center = img.at(160, 120);
    CHECK(center.x > center.z && center.x > 0.25f, "center pixel is reddish cube");
    Vec3 corner = img.at(2, 2);
    CHECK(corner.z > corner.x && corner.z > 0.5f, "corner pixel is sky blue");
    Vec3 bottom = img.at(160, 235);
    CHECK(bottom.y >= bottom.x, "bottom pixel is ground-ish, not cube red");

    // Deterministic: same scene renders identical pixels.
    Image again = renderer.render(scene, camera, 320, 240);
    bool identical = true;
    for (std::size_t i = 0; i < img.pixels.size(); ++i)
        if (img.pixels[i].x != again.pixels[i].x || img.pixels[i].y != again.pixels[i].y)
            identical = false;
    CHECK(identical, "render deterministic");

    // Depth ordering: near red cube must win over far blue cube at center.
    Scene depthScene;
    int cube = depthScene.addMesh(makeCube(1.0f));
    Entity far = depthScene.createEntity({0, 0, -3});
    depthScene.registry().add<MeshRenderer>(far, {cube, {0.1f, 0.1f, 0.9f}});
    Entity nearBox = depthScene.createEntity({0, 0, 0});
    depthScene.registry().add<MeshRenderer>(nearBox, {cube, {0.9f, 0.1f, 0.1f}});
    Entity sun = depthScene.createEntity();
    depthScene.registry().add<DirectionalLight>(sun, {{0, 0, -1}, {1, 1, 1}, 1.0f});
    Entity cam = depthScene.createEntity({0, 0, 5});
    depthScene.registry().add<Camera>(cam, {60.0f, 0.1f, 100.0f, {0, 0, 0}});
    Image dimg = renderer.render(depthScene, cam, 160, 120);
    Vec3 dc = dimg.at(80, 60);
    CHECK(dc.x > dc.z, "depth: near cube occludes far cube");

    // Sphere winding: center must be sphere color, not sky/interior.
    Scene sphereScene;
    int sphere = sphereScene.addMesh(makeSphere(0.5f));
    Entity ball = sphereScene.createEntity({0, 0, 0});
    if (auto* t = sphereScene.registry().get<Transform>(ball)) t->scale = {2, 2, 2};
    sphereScene.registry().add<MeshRenderer>(ball, {sphere, {0.2f, 0.8f, 0.2f}});
    Entity sSun = sphereScene.createEntity();
    sphereScene.registry().add<DirectionalLight>(sSun, {{0, 0, -1}, {1, 1, 1}, 1.0f});
    Entity sCam = sphereScene.createEntity({0, 0, 5});
    sphereScene.registry().add<Camera>(sCam, {60.0f, 0.1f, 100.0f, {0, 0, 0}});
    Image simg = renderer.render(sphereScene, sCam, 160, 120);
    Vec3 sc = simg.at(80, 60);
    CHECK(sc.y > sc.x && sc.y > 0.4f, "sphere center lit green");

    CHECK(img.savePPM("engine_test_output.ppm"), "ppm save");
}

static void testRHI() {
    auto software = rhi::createDevice(rhi::Backend::Software);
    CHECK(software->capabilities().available, "rhi software available");
    CHECK(software->createBuffer({1024, rhi::BufferUsage::Vertex}).valid(), "rhi software buffer");
    CHECK(!software->createBuffer({0, rhi::BufferUsage::Vertex}).valid(), "rhi empty buffer invalid");
    auto vulkan = rhi::createDevice(rhi::Backend::Vulkan);
    CHECK(!vulkan->capabilities().available, "rhi vulkan honestly unavailable for rendering");
    CHECK(!vulkan->createBuffer({1024, rhi::BufferUsage::Vertex}).valid(), "rhi vulkan stub no fake handles");
}

static void testSceneLoader() {
    SceneLoadResult loaded = loadSceneFile(SAMPLE_SCENE_PATH);
    CHECK(loaded.ok, "loader sample ok");
    CHECK(loaded.entityCount == 4, "loader sample entity count");
    CHECK(loaded.cameraFound, "loader sample camera found");
    CHECK(loaded.lightCount == 1, "loader sample light count");
    CHECK(loaded.warnings.empty(), "loader sample zero warnings");
    CHECK(loaded.errors.empty(), "loader sample zero errors");

    SoftwareRenderer renderer;
    Image before = renderer.render(loaded.scene, loaded.camera, 320, 240);
    Vec3 center = before.at(160, 120);
    CHECK(center.x > center.z, "loader sample center is cube");

    // Moving the cube (file id 3) must visibly change pixels (M0 acceptance 3).
    Entity cube = loaded.idMap[3];
    if (auto* t = loaded.scene.registry().get<Transform>(cube))
        t->position.x += 2.0f;
    Image after = renderer.render(loaded.scene, loaded.camera, 320, 240);
    std::size_t differing = 0;
    for (std::size_t i = 0; i < before.pixels.size(); ++i) {
        Vec3 d = before.pixels[i] - after.pixels[i];
        if (std::fabs(d.x) + std::fabs(d.y) + std::fabs(d.z) > 0.05f) ++differing;
    }
    CHECK(differing > 500, "loader moving cube changes many pixels");

    // Validation: duplicate ids rejected.
    auto dup = loadSceneJson(
        R"({"format":"triforge-scene","version":1,"entities":[{"id":1,"name":"A"},{"id":1,"name":"B"}]})");
    CHECK(!dup.ok && !dup.errors.empty(), "loader duplicate id rejected");
    // Wrong format rejected.
    auto badFormat = loadSceneJson(R"({"format":"other","version":1,"entities":[]})");
    CHECK(!badFormat.ok, "loader wrong format rejected");
    // Parent cycle rejected.
    auto cycle = loadSceneJson(
        R"({"format":"triforge-scene","version":1,"entities":[{"id":1,"parent":2,"name":"A"},{"id":2,"parent":1,"name":"B"}]})");
    CHECK(!cycle.ok, "loader parent cycle rejected");
    // Missing parent rejected.
    auto orphan = loadSceneJson(
        R"({"format":"triforge-scene","version":1,"entities":[{"id":1,"parent":99,"name":"A"}]})");
    CHECK(!orphan.ok, "loader missing parent rejected");
    // Unknown component warns but loads.
    auto unknown = loadSceneJson(
        R"({"format":"triforge-scene","version":1,"entities":[{"id":1,"name":"A","components":{"rigidbody":{"mass":2}}}]})");
    CHECK(unknown.ok && unknown.warnings.size() == 1, "loader unknown component warns, loads");
    // Absolute gltf path rejected.
    auto absGltf = loadSceneJson(
        R"({"format":"triforge-scene","version":1,"entities":[{"id":1,"name":"A","components":{"mesh":{"kind":"gltf","path":"/etc/hero.glb"}}}]})");
    CHECK(!absGltf.ok, "loader absolute gltf path rejected");
    // Euler XYZ: yaw 90 about Y maps +X to -Z.
    CHECK(nearVec(eulerXYZDegrees({0, 90, 0}).rotate({1, 0, 0}), {0, 0, -1}, 1e-5f),
          "loader euler yaw");

    // Contract v2 physics sample: loads, counts bodies, cube settles.
    SceneLoadResult phys = loadSceneFile(std::string(SAMPLES_DIR) +
                                         "/physics-v2.tfscene.json");
    CHECK(phys.ok && phys.warnings.empty(), "loader v2 physics sample ok");
    CHECK(phys.physicsBodyCount == 4, "loader v2 physics body count");
    {
        PhysicsWorld world;
        for (int i = 0; i < 240; ++i) world.step(phys.scene, 1.0f / 60.0f);
        const Transform* cubeT =
            phys.scene.registry().get<Transform>(phys.idMap[4]);
        CHECK(cubeT && std::fabs(cubeT->position.y - 0.5f) < 0.05f,
              "loader v2 cube settles on ground at y=0.5");
        const Collider* trig =
            phys.scene.registry().get<Collider>(phys.idMap[6]);
        CHECK(trig && trig->isTrigger &&
                  trig->shape == ColliderShape::Capsule,
              "loader v2 capsule trigger parsed");
    }
    // v1 file with physics is rejected, v1 without physics unchanged.
    auto v1phys = loadSceneJson(
        R"({"format":"triforge-scene","version":1,"entities":[{"id":1,"name":"A","components":{"physics":{"body":"static"}}}]})");
    CHECK(!v1phys.ok, "loader v1 physics rejected");
    // Non-root physics rejected.
    auto child = loadSceneJson(
        R"({"format":"triforge-scene","version":2,"entities":[{"id":1,"name":"P"},{"id":2,"parent":1,"name":"C","components":{"physics":{"body":"dynamic"}}}]})");
    CHECK(!child.ok, "loader v2 non-root physics rejected");
    // Invalid values rejected explicitly (no clamping).
    auto kinematic = loadSceneJson(
        R"({"format":"triforge-scene","version":2,"entities":[{"id":1,"name":"A","components":{"physics":{"body":"kinematic"}}}]})");
    CHECK(!kinematic.ok, "loader v2 kinematic rejected");
    auto zeroMass = loadSceneJson(
        R"({"format":"triforge-scene","version":2,"entities":[{"id":1,"name":"A","components":{"physics":{"body":"dynamic","mass":0}}}]})");
    CHECK(!zeroMass.ok, "loader v2 dynamic mass 0 rejected");
    auto badRest = loadSceneJson(
        R"({"format":"triforge-scene","version":2,"entities":[{"id":1,"name":"A","components":{"physics":{"restitution":1.5}}}]})");
    CHECK(!badRest.ok, "loader v2 restitution > 1 rejected");
    auto badFriction = loadSceneJson(
        R"({"format":"triforge-scene","version":2,"entities":[{"id":1,"name":"A","components":{"physics":{"friction":-0.1}}}]})");
    CHECK(!badFriction.ok, "loader v2 negative friction rejected");
    auto typo = loadSceneJson(
        R"({"format":"triforge-scene","version":2,"entities":[{"id":1,"name":"A","components":{"physics":{"gravityScale":2}}}]})");
    CHECK(!typo.ok, "loader v2 unknown physics field rejected");
    auto badCollider = loadSceneJson(
        R"({"format":"triforge-scene","version":2,"entities":[{"id":1,"name":"A","components":{"physics":{"collider":{"kind":"plane"}}}}]})");
    CHECK(!badCollider.ok, "loader v2 plane collider rejected");
    auto badDims = loadSceneJson(
        R"({"format":"triforge-scene","version":2,"entities":[{"id":1,"name":"A","components":{"physics":{"collider":{"kind":"box","half_extents":[0.5,0,0.5]}}}}]})");
    CHECK(!badDims.ok, "loader v2 zero half_extent rejected");
    // Defaults: bare physics object = dynamic box, mass 1.
    auto defaults = loadSceneJson(
        R"({"format":"triforge-scene","version":2,"entities":[{"id":1,"name":"A","components":{"physics":{}}}]})");
    CHECK(defaults.ok && defaults.physicsBodyCount == 1,
          "loader v2 bare physics defaults load");
}


static Event keyEvent(EventType type, KeyCode key, bool repeat = false) {
    Event e; e.type = type; e.key = key; e.keyRepeat = repeat; return e;
}

static void testPlatform() {
    PlatformCapabilities caps = platformCapabilities();
    CHECK(caps.headlessAvailable, "platform headless available");
#if defined(ENGINE_HAS_X11)
    {
        const char* disp = std::getenv("DISPLAY");
        bool expectNative = disp != nullptr && disp[0] != '\0';
        CHECK(caps.nativeWindowAvailable == expectNative,
              "platform native availability matches DISPLAY");
        CHECK(caps.backend == WindowBackend::X11, "platform backend is x11 when compiled");
    }
#else
    CHECK(!caps.nativeWindowAvailable, "platform native window honestly unavailable");
#endif
    CHECK(!caps.status.empty(), "platform status reported");

    std::string error;
    auto native = createWindow(WindowBackend::Win32, {"T", 800, 600, true}, &error);
    CHECK(native == nullptr && !error.empty(), "platform native backend refused with reason");

    auto window = createWindow(WindowBackend::Headless, {"TriForge", 1280, 720, true});
    CHECK(window != nullptr && window->isOpen(), "headless window open");
    CHECK(window->width() == 1280 && window->height() == 720, "headless window size");
    CHECK(window->nativeHandle() == nullptr, "headless window has no native handle");
    auto* headless = dynamic_cast<HeadlessWindow*>(window.get());
    CHECK(headless != nullptr, "headless window type");
    headless->injectResize(800, 600);
    headless->injectEvent(keyEvent(EventType::KeyDown, KeyCode::W));
    std::vector<Event> events;
    std::size_t polled = window->pollEvents(events);
    CHECK(polled == 2 && events.size() == 2, "headless events polled");
    CHECK(window->width() == 800 && window->height() == 600, "headless resize applied");
    events.clear();
    CHECK(window->pollEvents(events) == 0, "headless queue drained");
    headless->injectClose();
    window->pollEvents(events);
    CHECK(!window->isOpen(), "headless close applied");
    CHECK(events.size() == 1 && events[0].type == EventType::WindowClose,
          "headless close event delivered");
}

static void testInput() {
    InputSystem input;
    input.beginFrame();
    input.handleEvent(keyEvent(EventType::KeyDown, KeyCode::W));
    CHECK(input.keyDown(KeyCode::W) && input.keyPressed(KeyCode::W), "input key down+pressed");
    CHECK(input.actionDown(Action::MoveForward), "input W maps to MoveForward");
    CHECK(input.actionPressed(Action::MoveForward), "input action pressed edge");
    CHECK(near(input.axis(Action::MoveForward, Action::MoveBack), 1.0f), "input axis forward");

    input.beginFrame(); // held state persists, edge clears
    CHECK(input.keyDown(KeyCode::W) && !input.keyPressed(KeyCode::W), "input held, edge cleared");
    input.handleEvent(keyEvent(EventType::KeyDown, KeyCode::W, true)); // auto-repeat
    CHECK(!input.keyPressed(KeyCode::W), "input repeat is not a new press");
    input.handleEvent(keyEvent(EventType::KeyDown, KeyCode::S));
    CHECK(near(input.axis(Action::MoveForward, Action::MoveBack), 0.0f),
          "input opposing keys cancel");
    input.handleEvent(keyEvent(EventType::KeyUp, KeyCode::W));
    CHECK(input.keyReleased(KeyCode::W) && !input.keyDown(KeyCode::W), "input key released");
    CHECK(near(input.axis(Action::MoveForward, Action::MoveBack), -1.0f), "input axis back");

    // Mouse: move delta accumulates per frame, buttons map to actions.
    input.beginFrame();
    Event move; move.type = EventType::MouseMove; move.x = 110; move.y = 90;
    move.deltaX = 10; move.deltaY = -5;
    input.handleEvent(move);
    Event move2 = move; move2.x = 115; move2.deltaX = 5; move2.deltaY = 0;
    input.handleEvent(move2);
    CHECK(near(input.mouseDelta().x, 15.0f) && near(input.mouseDelta().y, -5.0f),
          "input mouse delta accumulates");
    CHECK(near(input.mousePosition().x, 115.0f), "input mouse position");
    Event rmb; rmb.type = EventType::MouseButtonDown; rmb.button = MouseButton::Right;
    input.handleEvent(rmb);
    CHECK(input.actionDown(Action::Orbit) && input.actionPressed(Action::Orbit),
          "input right mouse maps to Orbit");
    Event wheel; wheel.type = EventType::MouseWheel; wheel.deltaY = 2.0f;
    input.handleEvent(wheel);
    CHECK(near(input.wheelDelta(), 2.0f), "input wheel delta");
    input.beginFrame();
    CHECK(near(input.mouseDelta().x, 0.0f) && near(input.wheelDelta(), 0.0f),
          "input deltas cleared next frame");
    CHECK(input.actionDown(Action::Orbit), "input button held across frames");

    // Touch drag.
    Event touchDown; touchDown.type = EventType::TouchDown; touchDown.touchId = 7;
    touchDown.x = 100; touchDown.y = 100;
    input.handleEvent(touchDown);
    Event touchMove; touchMove.type = EventType::TouchMove; touchMove.touchId = 7;
    touchMove.x = 130; touchMove.y = 80;
    input.handleEvent(touchMove);
    CHECK(input.touches().size() == 1, "input touch tracked");
    CHECK(near(input.primaryTouchDelta().x, 30.0f) &&
          near(input.primaryTouchDelta().y, -20.0f), "input touch delta");
    Event touchUp; touchUp.type = EventType::TouchUp; touchUp.touchId = 7;
    input.handleEvent(touchUp);
    CHECK(input.touches().empty(), "input touch released");

    // Focus loss clears held state (no stuck keys).
    input.handleEvent(keyEvent(EventType::KeyDown, KeyCode::A));
    Event focusLost; focusLost.type = EventType::WindowFocusLost;
    input.handleEvent(focusLost);
    CHECK(!input.keyDown(KeyCode::A) && !input.actionDown(Action::Orbit),
          "input focus loss clears held state");
    CHECK(!input.focused(), "input focus state");

    // Rebinding.
    input.clearBindings(Action::Jump);
    input.bindKey(Action::Jump, KeyCode::F);
    input.beginFrame();
    input.handleEvent(keyEvent(EventType::KeyDown, KeyCode::Space));
    CHECK(!input.actionDown(Action::Jump), "input cleared binding inactive");
    input.handleEvent(keyEvent(EventType::KeyDown, KeyCode::F));
    CHECK(input.actionDown(Action::Jump), "input rebound key active");
}

static void testFrameLoop() {
    FixedStepLoop loop(1.0 / 60.0);
    double simulated = 0;
    auto update = [&](double dt) { simulated += dt; };
    // Half a step: no update yet, alpha 0.5.
    CHECK(loop.advance(1.0 / 120.0, update) == 0, "loop sub-step frame runs 0 updates");
    CHECK(near(static_cast<float>(loop.interpolationAlpha()), 0.5f, 1e-6f),
          "loop interpolation alpha");
    // Another half step completes one update.
    CHECK(loop.advance(1.0 / 120.0, update) == 1, "loop accumulated step runs");
    // Exactly 3 steps of frame time.
    CHECK(loop.advance(3.0 / 60.0, update) == 3, "loop 3 steps");
    CHECK(loop.stats().totalUpdates == 4, "loop total updates");
    CHECK(near(static_cast<float>(simulated), static_cast<float>(4.0 / 60.0), 1e-6f),
          "loop simulated time exact");
    CHECK(loop.stats().totalFrames == 3, "loop total frames");
    CHECK(loop.stats().fps > 0, "loop fps tracked");
    // Huge hitch: clamped to maxFrameTime and maxSteps, excess dropped.
    FixedStepLoop hitch(1.0 / 60.0, 0.25, 8);
    int steps = hitch.advance(10.0, update);
    CHECK(steps == 8, "loop hitch capped at max steps");
    CHECK(hitch.droppedTime() > 9.0, "loop dropped time counted");
    CHECK(hitch.interpolationAlpha() < 1.0, "loop alpha stays below 1 after drop");
    // Negative/NaN dt treated as zero, no crash.
    CHECK(loop.advance(-1.0, update) == 0, "loop negative dt ignored");
    // Phase stats split.
    loop.recordPhaseTimes(2.0, 6.0);
    loop.advance(1.0 / 60.0, update);
    loop.recordPhaseTimes(2.0, 6.0);
    CHECK(loop.stats().updateMs > 0 && loop.stats().renderMs > loop.stats().updateMs,
          "loop update/render split recorded");
    Stopwatch watch;
    CHECK(watch.elapsedMs() >= 0, "stopwatch monotonic non-negative");
}

static void testCameraControllers() {
    // Fly: W for 1 second at 5 u/s moves 5 units along -Z.
    {
        InputSystem input;
        FlyCamera fly;
        fly.position = {0, 0, 0};
        input.beginFrame();
        input.handleEvent(keyEvent(EventType::KeyDown, KeyCode::W));
        fly.update(input, 1.0f);
        CHECK(nearVec(fly.position, {0, 0, -5}, 1e-4f), "fly forward movement");
        // Sprint triples speed; D strafes right (+X when facing -Z).
        input.handleEvent(keyEvent(EventType::KeyDown, KeyCode::LeftShift));
        input.handleEvent(keyEvent(EventType::KeyDown, KeyCode::D));
        fly.update(input, 1.0f);
        CHECK(fly.position.x > 14.0f && fly.position.z < -19.0f, "fly sprint + strafe");
    }
    // Fly look: mouse right with Orbit held yaws; without Orbit, no look.
    {
        InputSystem input;
        FlyCamera fly;
        input.beginFrame();
        Event move; move.type = EventType::MouseMove; move.deltaX = 100; move.deltaY = 0;
        input.handleEvent(move);
        fly.update(input, 0.016f);
        CHECK(near(fly.yawDegrees, 0.0f), "fly no look without orbit button");
        Event rmb; rmb.type = EventType::MouseButtonDown; rmb.button = MouseButton::Right;
        input.handleEvent(rmb);
        fly.update(input, 0.016f);
        CHECK(fly.yawDegrees < -10.0f, "fly mouse look yaws");
        CHECK(fly.forward().x > 0.2f, "fly forward turned right");
    }
    // Orbit: drag changes yaw/pitch, wheel zooms, position stays at distance.
    {
        InputSystem input;
        OrbitCamera orbit;
        orbit.target = {0, 0, 0};
        orbit.distance = 10.0f;
        orbit.pitchDegrees = 0;
        CHECK(nearVec(orbit.position(), {0, 0, 10}, 1e-4f), "orbit initial position");
        input.beginFrame();
        Event rmb; rmb.type = EventType::MouseButtonDown; rmb.button = MouseButton::Right;
        input.handleEvent(rmb);
        Event move; move.type = EventType::MouseMove; move.deltaX = 100; move.deltaY = 50;
        input.handleEvent(move);
        Event wheel; wheel.type = EventType::MouseWheel; wheel.deltaY = 2.0f;
        input.handleEvent(wheel);
        orbit.update(input, 0.016f);
        CHECK(orbit.yawDegrees < -30.0f, "orbit drag yaws");
        CHECK(orbit.pitchDegrees > 10.0f, "orbit drag pitches");
        CHECK(orbit.distance < 10.0f, "orbit wheel zooms in");
        float dist = (orbit.position() - orbit.target).length();
        CHECK(near(dist, orbit.distance, 1e-3f), "orbit position at distance from target");
        // Pitch clamp at poles.
        InputSystem input2;
        input2.beginFrame();
        input2.handleEvent(rmb);
        Event bigMove; bigMove.type = EventType::MouseMove; bigMove.deltaY = 100000;
        input2.handleEvent(bigMove);
        orbit.update(input2, 0.016f);
        CHECK(orbit.pitchDegrees <= 89.0f, "orbit pitch clamped");
    }
    // applyTo writes Transform + Camera.target; renderer sees the move.
    {
        Scene scene;
        int cube = scene.addMesh(makeCube(1.6f));
        Entity box = scene.createEntity({0, 0, 0});
        scene.registry().add<MeshRenderer>(box, {cube, {0.85f, 0.35f, 0.2f}});
        Entity sun = scene.createEntity();
        scene.registry().add<DirectionalLight>(sun, {{0, 0, -1}, {1, 1, 1}, 1.0f});
        Entity cam = scene.createEntity({0, 0, 6});
        scene.registry().add<Camera>(cam, {58.0f, 0.1f, 100.0f, {0, 0, 0}});
        OrbitCamera orbit;
        orbit.distance = 6.0f;
        orbit.pitchDegrees = 0;
        orbit.applyTo(scene, cam);
        SoftwareRenderer renderer;
        Image img = renderer.render(scene, cam, 160, 120);
        Vec3 center = img.at(80, 60);
        CHECK(center.x > center.z, "orbit camera applied, cube centered");
    }
}

static void testVulkanProbe() {
    VulkanProbeResult probe = probeVulkan();
    CHECK(!probe.renderingAvailable, "vulkan rendering honestly not available");
    CHECK(!probe.status.empty(), "vulkan probe status reported");
    if (probe.loaderFound && probe.versionQueried) {
        CHECK(probe.apiMajor >= 1, "vulkan loader API major >= 1");
    } else {
        // No loader on this machine is a valid honest outcome too.
        CHECK(!probe.versionQueried || probe.loaderFound, "vulkan probe consistent");
    }
    CHECK(!probe.deviceStatus.empty(), "vulkan device status reported");
    if (!probe.loaderFound) {
        CHECK(probe.devices.empty() && !probe.instanceCreated,
              "vulkan no loader means no devices");
    }
    if (probe.instanceCreated && probe.devices.empty()) {
        CHECK(probe.deviceStatus.find("0 physical devices") != std::string::npos,
              "vulkan zero devices honestly reported");
    }
    for (const auto& d : probe.devices) {
        CHECK(!d.name.empty(), "vulkan device has name");
        CHECK(d.queueFamilyCount > 0, "vulkan device has queue families");
    }
    auto vulkan = rhi::createDevice(rhi::Backend::Vulkan);
    CHECK(!vulkan->capabilities().available, "rhi vulkan still unavailable for rendering");
    CHECK(vulkan->capabilities().status.find("Vulkan") != std::string::npos,
          "rhi vulkan status mentions probe");
}

static void testGltf() {
    // Embedded-base64 sample cube.
    Scene scene;
    GltfLoadResult loaded = loadGltfFile(SAMPLE_GLTF_PATH, scene);
    CHECK(loaded.ok, "gltf sample loads");
    CHECK(loaded.meshCount == 1, "gltf sample mesh count");
    CHECK(loaded.triangleCount == 12, "gltf sample triangle count");
    CHECK(loaded.renderables.size() == 1, "gltf sample renderable");
    CHECK(loaded.warnings.empty(), "gltf sample zero warnings");
    if (!loaded.renderables.empty()) {
        const MeshRenderer* r = scene.registry().get<MeshRenderer>(loaded.renderables[0]);
        CHECK(r != nullptr && near(r->baseColor.x, 0.85f) && near(r->roughness, 0.45f),
              "gltf material imported");
        const Mesh* mesh = scene.mesh(r ? r->meshId : -1);
        CHECK(mesh != nullptr && mesh->vertices.size() == 24 && mesh->indices.size() == 36,
              "gltf geometry imported");
    }
    // Render it: center must be the orange cube.
    Entity sun = scene.createEntity();
    scene.registry().add<DirectionalLight>(sun, {{-0.5f, -1, -0.35f}, {1, 1, 1}, 1.2f});
    Entity cam = scene.createEntity({0, 1.5f, 5.5f});
    scene.registry().add<Camera>(cam, {58.0f, 0.1f, 100.0f, {0, 0, 0}});
    SoftwareRenderer renderer;
    RenderStats stats;
    Image img = renderer.render(scene, cam, 320, 240, &stats);
    CHECK(stats.trianglesSubmitted == 12, "gltf render triangles submitted");
    Vec3 center = img.at(160, 120);
    CHECK(center.x > center.z && center.x > 0.25f, "gltf cube center pixel orange");

    // External buffer file + node hierarchy, written to a temp dir.
    namespace fs = std::filesystem;
    fs::path dir = fs::temp_directory_path() / "triforge_gltf_test";
    fs::create_directories(dir);
    {
        // One triangle, positions only (normals computed), uint32 indices.
        float positions[9] = {-1, -1, 0, 1, -1, 0, 0, 1, 0};
        std::uint32_t indices[3] = {0, 1, 2};
        std::ofstream bin(dir / "tri.bin", std::ios::binary);
        bin.write(reinterpret_cast<const char*>(positions), sizeof(positions));
        bin.write(reinterpret_cast<const char*>(indices), sizeof(indices));
        std::ofstream gltf(dir / "tri.gltf");
        gltf << R"({"asset":{"version":"2.0"},"scene":0,
          "scenes":[{"nodes":[0]}],
          "nodes":[{"name":"Parent","translation":[0,0,0],"children":[1]},
                   {"name":"Tri","mesh":0,"translation":[0,0,0]}],
          "meshes":[{"primitives":[{"attributes":{"POSITION":0},"indices":1,
            "material":0}]}],
          "materials":[{"pbrMetallicRoughness":{"baseColorFactor":[0.2,0.8,0.2,1],
            "roughnessFactor":0.9,"metallicFactor":0.1}}],
          "buffers":[{"byteLength":48,"uri":"tri.bin"}],
          "bufferViews":[{"buffer":0,"byteOffset":0,"byteLength":36},
                         {"buffer":0,"byteOffset":36,"byteLength":12}],
          "accessors":[{"bufferView":0,"componentType":5126,"count":3,"type":"VEC3"},
                       {"bufferView":1,"componentType":5125,"count":3,"type":"SCALAR"}]})";
    }
    Scene triScene;
    GltfLoadResult tri = loadGltfFile((dir / "tri.gltf").string(), triScene);
    CHECK(tri.ok, "gltf external buffer loads");
    CHECK(tri.triangleCount == 1, "gltf external triangle count");
    CHECK(tri.entityCount == 2, "gltf hierarchy entities");
    bool warnedNormals = false;
    for (const auto& w : tri.warnings)
        if (w.find("NORMAL") != std::string::npos) warnedNormals = true;
    CHECK(warnedNormals, "gltf missing normals warned + computed");
    Entity triSun = triScene.createEntity();
    triScene.registry().add<DirectionalLight>(triSun, {{0, 0, -1}, {1, 1, 1}, 1.0f});
    Entity triCam = triScene.createEntity({0, 0, 4});
    triScene.registry().add<Camera>(triCam, {58.0f, 0.1f, 100.0f, {0, 0, 0}});
    Image triImg = renderer.render(triScene, triCam, 160, 120);
    Vec3 triCenter = triImg.at(80, 60);
    CHECK(triCenter.y > triCenter.x, "gltf external triangle renders green");
    fs::remove_all(dir);

    // Unsupported things warn / error honestly, never fake.
    Scene badScene;
    auto glb = loadGltfFile("model.glb", badScene);
    CHECK(!glb.ok && !glb.errors.empty(), "gltf glb rejected with reason");
    auto missing = loadGltfFile("does_not_exist.gltf", badScene);
    CHECK(!missing.ok, "gltf missing file rejected");
    auto badVersion = loadGltfJson(R"({"asset":{"version":"1.0"}})", "", badScene);
    CHECK(!badVersion.ok, "gltf 1.x rejected");
    // Non-triangle mode primitive is skipped with a warning.
    Scene modeScene;
    auto modeResult = loadGltfJson(
        R"({"asset":{"version":"2.0"},"meshes":[{"primitives":[
             {"attributes":{"POSITION":0},"mode":1}]}],
            "buffers":[{"byteLength":12,"uri":"data:application/octet-stream;base64,AAAAAAAAAAAAAAAA"}],
            "bufferViews":[{"buffer":0,"byteLength":12}],
            "accessors":[{"bufferView":0,"componentType":5126,"count":1,"type":"VEC3"}]})",
        "", modeScene);
    bool warnedMode = false;
    for (const auto& w : modeResult.warnings)
        if (w.find("mode") != std::string::npos) warnedMode = true;
    CHECK(warnedMode, "gltf non-triangle mode warned");

    // Contract scene referencing the sample glTF imports and renders.
    std::string sceneJson = std::string(
        R"({"format":"triforge-scene","version":1,"name":"GltfScene","entities":[
          {"id":1,"name":"Cam","transform":{"position":[0,0.6,5.5]},
           "components":{"camera":{"fov_y_deg":58}}},
          {"id":2,"name":"Sun","transform":{"rotation_euler_deg":[-50,-30,0]},
           "components":{"light":{"type":"directional","intensity":1.2}}},
          {"id":3,"name":"Imported","components":{"mesh":{"kind":"gltf","path":"cube.gltf"}}}
        ]})");
    SceneLoadResult contract = loadSceneJson(sceneJson, SAMPLES_DIR);
    CHECK(contract.ok, "contract gltf scene loads");
    CHECK(contract.warnings.empty(), "contract gltf scene zero warnings");
    Image contractImg = renderer.render(contract.scene, contract.camera, 320, 240);
    Vec3 cc = contractImg.at(160, 120);
    CHECK(cc.x > cc.z, "contract gltf cube renders at center");
}


static void testTexturesAndSky() {
    // sRGB round-trip.
    CHECK(near(linearToSrgb(srgbToLinear(0.5f)), 0.5f, 1e-4f), "srgb round trip");
    CHECK(near(srgbToLinear(1.0f), 1.0f) && near(srgbToLinear(0.0f), 0.0f),
          "srgb endpoints");

    // PPM P6 with comment + maxval scaling.
    {
        std::string ppm = "P6\n# comment\n2 1\n255\n";
        std::uint8_t px[6] = {255, 0, 0, 0, 128, 255};
        ppm.append(reinterpret_cast<const char*>(px), 6);
        auto img = decodeImage(reinterpret_cast<const std::uint8_t*>(ppm.data()),
                               ppm.size(), "test.ppm");
        CHECK(img.ok && img.image.width == 2 && img.image.height == 1, "ppm p6 loads");
        CHECK(img.ok && img.image.rgba[0] == 255 && img.image.rgba[5] == 128 &&
                  img.image.rgba[6] == 255 && img.image.rgba[7] == 255,
              "ppm p6 pixels + alpha");
        std::string p3 = "P3 1 1 100 100 50 0";
        auto img3 = decodeImage(reinterpret_cast<const std::uint8_t*>(p3.data()),
                                p3.size(), "test.ppm");
        CHECK(img3.ok && img3.image.rgba[0] == 255 && img3.image.rgba[1] == 128,
              "ppm p3 maxval scaled");
        std::string trunc = "P6 4 4 255\nabc";
        auto bad = decodeImage(reinterpret_cast<const std::uint8_t*>(trunc.data()),
                               trunc.size(), "test.ppm");
        CHECK(!bad.ok && !bad.error.empty(), "ppm truncated rejected");
    }
    // TGA uncompressed 24-bit bottom-origin + RLE 32-bit top-origin.
    {
        std::vector<std::uint8_t> tga(18, 0);
        tga[2] = 2; tga[12] = 2; tga[14] = 2; tga[16] = 24; // 2x2, bottom origin
        // Stored bottom row first, BGR: bottom = blue,white; top = red,green
        std::uint8_t px[12] = {255,0,0, 255,255,255, 0,0,255, 0,255,0};
        tga.insert(tga.end(), px, px + 12);
        auto img = decodeImage(tga.data(), tga.size(), "test.tga");
        CHECK(img.ok && img.image.width == 2, "tga uncompressed loads");
        // After flip, top-left must be red.
        CHECK(img.ok && img.image.rgba[0] == 255 && img.image.rgba[1] == 0 &&
                  img.image.rgba[2] == 0, "tga bottom origin flipped, BGR->RGB");
        std::vector<std::uint8_t> rle(18, 0);
        rle[2] = 10; rle[12] = 4; rle[14] = 1; rle[16] = 32; rle[17] = 0x28;
        rle.insert(rle.end(), {0x83, 30, 20, 10, 200}); // run of 4 BGRA
        auto img2 = decodeImage(rle.data(), rle.size(), "test.tga");
        CHECK(img2.ok && img2.image.rgba[0] == 10 && img2.image.rgba[1] == 20 &&
                  img2.image.rgba[2] == 30 && img2.image.rgba[3] == 200,
              "tga RLE run packet + alpha");
        std::uint8_t pngMagic[8] = {0x89, 'P', 'N', 'G', 13, 10, 26, 10};
        auto png = decodeImage(pngMagic, 8, "test.png");
        CHECK(!png.ok && png.error.find("PNG") != std::string::npos,
              "png honestly rejected (no decoder)");
    }
    // Mips + sampling.
    {
        Texture checker = makeCheckerTexture(256, 8, {1, 1, 1}, {0, 0, 0});
        CHECK(checker.mipCount() == 9, "checker full mip chain 256->1");
        CHECK(checker.mips[1].width == 128 && checker.mips.back().width == 1,
              "mip sizes halve to 1");
        Vec3 center = checker.sample(0.5f / 8, 0.5f / 8); // inside white cell
        CHECK(center.x > 0.9f, "checker white cell sample");
        Vec3 dark = checker.sample(1.5f / 8, 0.5f / 8);
        CHECK(dark.x < 0.1f, "checker black cell sample");
        Vec3 wrapped = checker.sample(1.0f + 0.5f / 8, 0.5f / 8);
        CHECK(near(wrapped.x, center.x, 0.01f), "texture repeat wrap");
        Vec3 farLod = checker.sample(0.3f, 0.7f, 8.0f);
        // Linear-space average of black/white is 0.5 linear = ~0.735 sRGB;
        // a naive sRGB-space average would give 0.5.
        CHECK(farLod.x > 0.68f && farLod.x < 0.79f,
              "highest mip averages in linear space");
        Texture grad = makeGradientTexture(64, 64, {1, 0, 0}, {0, 0, 1});
        CHECK(grad.sample(0.5f, 0.5f / 64).x > 0.9f && grad.sample(0.5f, 63.5f / 64).z > 0.9f,
              "gradient v=0 top, v=1 bottom");
        Vec3 lin = checker.sampleLinear(0.5f / 8, 0.5f / 8);
        CHECK(lin.x > 0.9f, "sampleLinear white stays white");
        Texture linearTex = makeTexture(checker.mips[0], "lin", false);
        CHECK(near(linearTex.sampleLinear(1.5f / 8, 0.5f / 8).x,
                   linearTex.sample(1.5f / 8, 0.5f / 8).x),
              "linear texture not decoded");
    }
    // Built-in UVs exist.
    {
        Mesh cube = makeCube();
        bool uvOk = true;
        for (const Vertex& v : cube.vertices)
            if (v.uv.x < 0 || v.uv.x > 1 || v.uv.y < 0 || v.uv.y > 1) uvOk = false;
        CHECK(uvOk && cube.vertices.size() == 24, "cube uvs in 0..1");
        Mesh sphere = makeSphere(0.5f, 24, 16);
        CHECK(sphere.vertices.front().uv.y == 0.0f &&
                  sphere.vertices.back().uv.y == 1.0f, "sphere uv poles");
    }
    // Textured software render: checker ground shows both colors,
    // untextured control differs.
    {
        auto buildScene = [](bool textured) {
            Scene scene;
            int plane = scene.addMesh(makePlane(16.0f));
            MeshRenderer mr{plane, {1, 1, 1}, 0.95f, 0.0f};
            if (textured) {
                mr.albedoTextureId = scene.addTexture(makeCheckerTexture(
                    256, 8, {0.9f, 0.9f, 0.9f}, {0.1f, 0.1f, 0.6f}));
                mr.uvScale = {8, 8};
            }
            Entity ground = scene.createEntity({0, -0.5f, -1});
            scene.registry().add<MeshRenderer>(ground, mr);
            Entity sun = scene.createEntity();
            scene.registry().add<DirectionalLight>(sun, {{0, -1, -0.2f}, {1, 1, 1}, 1.2f});
            Entity cam = scene.createEntity({0, 2.0f, 7.0f});
            scene.registry().add<Camera>(cam, {55.0f, 0.1f, 100.0f, {0, 0, 0}});
            return std::pair<Scene, Entity>(std::move(scene), cam);
        };
        SoftwareRenderer renderer;
        auto [texScene, texCam] = buildScene(true);
        Image tex = renderer.render(texScene, texCam, 320, 240);
        auto [plainScene, plainCam] = buildScene(false);
        Image plain = renderer.render(plainScene, plainCam, 320, 240);
        std::size_t diff = 0, blueish = 0, bright = 0;
        for (int y = 130; y < 240; ++y) {
            for (int x = 0; x < 320; ++x) {
                Vec3 a = tex.at(x, y), b = plain.at(x, y);
                if (std::fabs(a.x - b.x) + std::fabs(a.z - b.z) > 0.15f) ++diff;
                if (a.z > a.x + 0.08f) ++blueish;
                if (a.x > 0.55f) ++bright;
            }
        }
        CHECK(diff > 3000, "textured ground visibly differs from untextured");
        CHECK(blueish > 500 && bright > 500, "checker both colors visible on ground");
    }
    // Procedural sky + hemisphere ambient.
    {
        Vec3 sunDir = Vec3{-0.4f, 0.35f, -0.8f}.normalized();
        Vec3 atSun = skyRadiance(sunDir, sunDir, {1, 0.95f, 0.85f});
        Vec3 away = skyRadiance(Vec3{0.4f, 0.35f, 0.8f}.normalized(), sunDir,
                                {1, 0.95f, 0.85f});
        CHECK(atSun.x > 5.0f, "sun disc is HDR bright");
        CHECK(atSun.x > away.x * 4.0f, "sun disc brighter than sky away from sun");
        Vec3 zenith = skyRadiance({0, 1, 0}, sunDir, {1, 1, 1});
        Vec3 horizon = skyRadiance({0, 0.02f, -1}, sunDir, {1, 1, 1});
        CHECK(zenith.z > zenith.x && horizon.x > zenith.x,
              "sky zenith blue, horizon hazier");
        Vec3 up = hemisphereAmbient({0, 1, 0});
        Vec3 down = hemisphereAmbient({0, -1, 0});
        CHECK(up.z > down.z && up.x > down.x, "hemisphere ambient sky > ground");
        // Rendered sky: sun in frame makes a bright spot upper area.
        Scene scene;
        Entity sun = scene.createEntity();
        scene.registry().add<DirectionalLight>(
            sun, {{0.32f, -0.14f, 0.68f}, {1, 0.94f, 0.85f}, 1.9f});
        Entity cam = scene.createEntity({0, 1.9f, 7.5f});
        scene.registry().add<Camera>(cam, {55.0f, 0.1f, 100.0f, {0, 0.1f, 0}});
        SoftwareRenderer renderer;
        Image sky = renderer.render(scene, cam, 320, 240);
        float brightest = 0;
        for (int y = 0; y < 120; ++y)
            for (int x = 0; x < 320; ++x)
                brightest = std::max(brightest, sky.at(x, y).x);
        CHECK(brightest > 0.95f, "rendered sun disc near-white in frame");
        RenderSettings flat;
        flat.proceduralSky = false;
        Image flatImg = renderer.render(scene, cam, 320, 240, nullptr, flat);
        float flatBright = 0;
        for (int y = 0; y < 120; ++y)
            for (int x = 0; x < 320; ++x)
                flatBright = std::max(flatBright, flatImg.at(x, y).x);
        CHECK(flatBright < brightest, "flat gradient sky has no sun disc");
    }
    // glTF baseColorTexture: embedded PPM via bufferView + TEXCOORD_0.
    {
        namespace fs = std::filesystem;
        fs::path dir = fs::temp_directory_path() / "triforge_gltf_tex_test";
        fs::create_directories(dir);
        // 2x2 PPM: red, green / blue, white (top row first).
        std::string ppm = "P6\n2 2\n255\n";
        std::uint8_t px[12] = {255,0,0, 0,255,0, 0,0,255, 255,255,255};
        ppm.append(reinterpret_cast<const char*>(px), 12);
        std::ofstream img(dir / "tex.ppm", std::ios::binary);
        img << ppm;
        img.close();
        // Quad with UVs, external .bin: positions, uvs, indices.
        float positions[12] = {-1,-1,0, 1,-1,0, 1,1,0, -1,1,0};
        float uvs[8] = {0,1, 1,1, 1,0, 0,0};
        std::uint32_t indices[6] = {0,1,2, 0,2,3};
        std::ofstream bin(dir / "quad.bin", std::ios::binary);
        bin.write(reinterpret_cast<const char*>(positions), sizeof(positions));
        bin.write(reinterpret_cast<const char*>(uvs), sizeof(uvs));
        bin.write(reinterpret_cast<const char*>(indices), sizeof(indices));
        bin.close();
        std::ofstream gltf(dir / "quad.gltf");
        gltf << R"({"asset":{"version":"2.0"},"scene":0,
          "scenes":[{"nodes":[0]}],"nodes":[{"mesh":0}],
          "meshes":[{"primitives":[{"attributes":{"POSITION":0,"TEXCOORD_0":1},
            "indices":2,"material":0}]}],
          "materials":[{"pbrMetallicRoughness":{"baseColorFactor":[1,1,1,1],
            "roughnessFactor":0.9,"metallicFactor":0,
            "baseColorTexture":{"index":0}}}],
          "textures":[{"source":0}],
          "images":[{"uri":"tex.ppm","name":"quad-tex"}],
          "buffers":[{"byteLength":104,"uri":"quad.bin"}],
          "bufferViews":[{"buffer":0,"byteOffset":0,"byteLength":48},
                         {"buffer":0,"byteOffset":48,"byteLength":32},
                         {"buffer":0,"byteOffset":80,"byteLength":24}],
          "accessors":[{"bufferView":0,"componentType":5126,"count":4,"type":"VEC3"},
                       {"bufferView":1,"componentType":5126,"count":4,"type":"VEC2"},
                       {"bufferView":2,"componentType":5125,"count":6,"type":"SCALAR"}]})";
        gltf.close();
        Scene scene;
        GltfLoadResult loaded = loadGltfFile((dir / "quad.gltf").string(), scene);
        CHECK(loaded.ok, "gltf textured quad loads");
        CHECK(loaded.textureCount == 1 && scene.textureCount() == 1,
              "gltf baseColorTexture imported");
        const MeshRenderer* mr = loaded.renderables.empty()
            ? nullptr
            : scene.registry().get<MeshRenderer>(loaded.renderables[0]);
        CHECK(mr != nullptr && mr->albedoTextureId == 0,
              "gltf material albedo texture bound");
        const Mesh* mesh = mr ? scene.mesh(mr->meshId) : nullptr;
        CHECK(mesh != nullptr && near(mesh->vertices[2].uv.x, 1.0f) &&
                  near(mesh->vertices[2].uv.y, 0.0f), "gltf TEXCOORD_0 imported");
        Entity sun = scene.createEntity();
        scene.registry().add<DirectionalLight>(sun, {{0, 0, -1}, {1, 1, 1}, 1.2f});
        Entity cam = scene.createEntity({0, 0, 4});
        scene.registry().add<Camera>(cam, {58.0f, 0.1f, 100.0f, {0, 0, 0}});
        SoftwareRenderer renderer;
        Image imgOut = renderer.render(scene, cam, 160, 120);
        Vec3 topLeft = imgOut.at(55, 35);   // red quadrant
        Vec3 bottomRight = imgOut.at(105, 85); // white quadrant
        CHECK(topLeft.x > topLeft.z + 0.1f, "gltf texture red quadrant renders");
        CHECK(bottomRight.x > 0.4f && bottomRight.z > 0.4f,
              "gltf texture white quadrant renders");
        fs::remove_all(dir);
        // PNG image in glTF warns honestly, material falls back to factor.
        Scene pngScene;
        auto pngResult = loadGltfJson(
            R"({"asset":{"version":"2.0"},"scene":0,"scenes":[{"nodes":[0]}],
              "nodes":[{"mesh":0}],
              "meshes":[{"primitives":[{"attributes":{"POSITION":0},"material":0}]}],
              "materials":[{"pbrMetallicRoughness":{"baseColorTexture":{"index":0}}}],
              "textures":[{"source":0}],
              "images":[{"uri":"tex.png"}],
              "buffers":[{"byteLength":12,"uri":"data:application/octet-stream;base64,AAAAAAAAAAAAAAAA"}],
              "bufferViews":[{"buffer":0,"byteLength":12}],
              "accessors":[{"bufferView":0,"componentType":5126,"count":1,"type":"VEC3"}]})",
            "", pngScene);
        bool warnedPng = false;
        for (const auto& w : pngResult.warnings)
            if (w.find("PNG") != std::string::npos ||
                w.find("not loaded") != std::string::npos) warnedPng = true;
        CHECK(warnedPng && pngResult.textureCount == 0,
              "gltf PNG texture warned, not faked");
    }
}


static void testX11AndGl() {
    const char* disp = std::getenv("DISPLAY");
    bool haveDisplay = disp != nullptr && disp[0] != '\0';
#if !defined(ENGINE_HAS_X11)
    std::string error;
    auto refused = createWindow(WindowBackend::X11, {"T", 320, 240, true}, &error);
    CHECK(refused == nullptr && !error.empty(), "x11 not compiled: refused with reason");
    (void)haveDisplay;
    return;
#else
    if (!haveDisplay) {
        std::string error;
        auto refused = createWindow(WindowBackend::X11, {"T", 320, 240, true}, &error);
        CHECK(refused == nullptr && error.find("DISPLAY") != std::string::npos,
              "x11 no DISPLAY: refused with reason, not faked");
        std::printf("skip: X11/GL tests (no DISPLAY)\n");
        return;
    }
    std::string error;
    auto window = createWindow(WindowBackend::X11, {"TriForgeTest", 640, 480, true}, &error);
    CHECK(window != nullptr, "x11 window created");
    if (!window) { std::printf("x11 error: %s\n", error.c_str()); return; }
    CHECK(window->backend() == WindowBackend::X11, "x11 backend reported");
    CHECK(window->isOpen() && window->width() == 640 && window->height() == 480,
          "x11 window open with size");
    CHECK(window->nativeHandle() != nullptr, "x11 native window handle");
    CHECK(window->nativeDisplay() != nullptr, "x11 native display handle");
    CHECK(window->nativeGraphicsConfig() != nullptr, "x11 GLX config chosen");
    std::vector<Event> events;
    window->pollEvents(events); // drain map/configure noise

    // GL render of the contract sample scene vs software rasterizer.
    SceneLoadResult loaded = loadSceneFile(SAMPLE_SCENE_PATH);
    CHECK(loaded.ok && loaded.cameraFound, "gl test scene loads");
    SoftwareRenderer software;
    Image softImg = software.render(loaded.scene, loaded.camera, 640, 480);
    GlRenderer gl;
    GlRenderResult result = gl.render(*window, loaded.scene, loaded.camera, 640, 480);
    if (!result.ok) std::printf("gl error: %s\n", result.error.c_str());
    CHECK(result.ok, "gl render succeeded");
    CHECK(!result.renderer.empty() && !result.version.empty(),
          "gl renderer/version strings reported");
    std::printf("gl renderer: %s | %s\n", result.renderer.c_str(), result.version.c_str());
    std::printf("gl first frame (context+shaders+render): %.3f ms\n",
                result.stats.milliseconds);
    CHECK(result.stats.entitiesDrawn == 2, "gl entities drawn");
    CHECK(result.stats.trianglesSubmitted == 14, "gl triangles submitted");
    if (result.ok) {
        Vec3 center = result.image.at(320, 240);
        Vec3 softCenter = softImg.at(320, 240);
        CHECK(center.x > center.z && center.x > 0.25f, "gl center pixel is cube");
        CHECK(std::fabs(center.x - softCenter.x) < 0.25f &&
                  std::fabs(center.z - softCenter.z) < 0.25f,
              "gl center roughly matches software");
        Vec3 corner = result.image.at(4, 4);
        CHECK(corner.z > corner.x, "gl corner pixel is sky");
        Vec3 bottom = result.image.at(320, 470);
        CHECK(bottom.y >= bottom.x, "gl bottom pixel is ground/sky, not cube");
    }

    // Sphere + point light through GL too.
    {
        Scene scene;
        int sphere = scene.addMesh(makeSphere(0.8f));
        Entity ball = scene.createEntity({0, 0, 0});
        scene.registry().add<MeshRenderer>(ball, {sphere, {0.2f, 0.4f, 0.9f}});
        Entity sun = scene.createEntity();
        scene.registry().add<DirectionalLight>(sun, {{-0.5f, -1, -0.35f}, {1, 1, 1}, 1.2f});
        Entity point = scene.createEntity({2, 2, 3});
        scene.registry().add<PointLight>(point, {{1, 0.8f, 0.6f}, 0.8f, 10.0f});
        Entity cam = scene.createEntity({0, 0.5f, 5.5f});
        scene.registry().add<Camera>(cam, {58.0f, 0.1f, 100.0f, {0, 0, 0}});
        GlRenderResult sphereResult = gl.render(*window, scene, cam, 640, 480);
        CHECK(sphereResult.ok, "gl sphere render succeeded");
        std::printf("gl cached-context frame: %.3f ms\n",
                    sphereResult.stats.milliseconds);
        if (sphereResult.ok) {
            Vec3 c = sphereResult.image.at(320, 240);
            CHECK(c.z > c.x, "gl sphere center pixel blue");
            CHECK(sphereResult.stats.trianglesSubmitted > 100,
                  "gl sphere triangles submitted");
        }
    }

    // GPU mesh/texture cache: second render hits, invalidation re-uploads.
    {
        Scene scene;
        int cube = scene.addMesh(makeCube(1.2f));
        int plane = scene.addMesh(makePlane(10.0f));
        MeshRenderer groundMr{plane, {1, 1, 1}, 0.95f, 0.0f};
        groundMr.albedoTextureId = scene.addTexture(makeCheckerTexture(128, 4));
        groundMr.uvScale = {6, 6};
        Entity ground = scene.createEntity({0, -0.6f, 0});
        scene.registry().add<MeshRenderer>(ground, groundMr);
        Entity box = scene.createEntity({0, 0.2f, 0});
        scene.registry().add<MeshRenderer>(box, {cube, {0.85f, 0.4f, 0.2f}, 0.5f, 0.0f});
        Entity sun = scene.createEntity();
        scene.registry().add<DirectionalLight>(sun, {{-0.5f, -1, -0.35f}, {1, 1, 1}, 1.2f});
        Entity cam = scene.createEntity({0, 1.6f, 6.0f});
        scene.registry().add<Camera>(cam, {58.0f, 0.1f, 100.0f, {0, 0, 0}});
        GlCacheStats before = gl.cacheStats();
        GlRenderResult first = gl.render(*window, scene, cam, 640, 480);
        GlCacheStats afterFirst = gl.cacheStats();
        CHECK(first.ok, "gl textured scene renders");
        CHECK(afterFirst.meshUploads == before.meshUploads + 2,
              "cache uploads each mesh once");
        CHECK(afterFirst.textureUploads == before.textureUploads + 1,
              "cache uploads texture once");
        if (first.ok) {
            Vec3 groundPx = first.image.at(320, 440);
            CHECK(groundPx.x > 0.1f, "gl textured ground pixel lit");
        }
        GlRenderResult second = gl.render(*window, scene, cam, 640, 480);
        GlCacheStats afterSecond = gl.cacheStats();
        CHECK(second.ok && afterSecond.meshUploads == afterFirst.meshUploads &&
                  afterSecond.textureUploads == afterFirst.textureUploads,
              "cache second frame no re-upload");
        CHECK(afterSecond.meshHits > afterFirst.meshHits &&
                  afterSecond.textureHits > afterFirst.textureHits,
              "cache second frame hits");
        scene.touchMesh(cube);
        GlRenderResult third = gl.render(*window, scene, cam, 640, 480);
        GlCacheStats afterThird = gl.cacheStats();
        CHECK(third.ok && afterThird.meshUploads == afterSecond.meshUploads + 1,
              "cache mesh version bump re-uploads one mesh");
        if (auto* tex = scene.textureMutable(groundMr.albedoTextureId)) (void)tex;
        GlRenderResult fourth = gl.render(*window, scene, cam, 640, 480);
        GlCacheStats afterFourth = gl.cacheStats();
        CHECK(fourth.ok &&
                  afterFourth.textureUploads == afterThird.textureUploads + 1,
              "cache texture version bump re-uploads texture");
        std::printf("gl cache: %zu meshes (%zu uploads, %zu hits), "
                    "%zu textures (%zu uploads, %zu hits)\n",
                    afterFourth.meshesCached, afterFourth.meshUploads,
                    afterFourth.meshHits, afterFourth.texturesCached,
                    afterFourth.textureUploads, afterFourth.textureHits);
    }

    // Headless window must be refused by GL renderer.
    {
        auto headless = createWindow(WindowBackend::Headless, {"H", 640, 480, true});
        GlRenderResult refused = gl.render(*headless, loaded.scene, loaded.camera, 640, 480);
        CHECK(!refused.ok && !refused.error.empty(), "gl headless window refused");
    }

    // Synthetic X events must translate into engine events.
    {
        Display* dpy = static_cast<Display*>(window->nativeDisplay());
        Window win = static_cast<Window>(
            reinterpret_cast<std::uintptr_t>(window->nativeHandle()));
        XEvent xev{};
        xev.xkey.type = KeyPress;
        xev.xkey.display = dpy;
        xev.xkey.window = win;
        xev.xkey.keycode = XKeysymToKeycode(dpy, XK_w);
        xev.xkey.x = 10; xev.xkey.y = 20;
        XSendEvent(dpy, win, True, KeyPressMask, &xev);
        XEvent bev{};
        bev.xbutton.type = ButtonPress;
        bev.xbutton.display = dpy;
        bev.xbutton.window = win;
        bev.xbutton.button = 1;
        bev.xbutton.x = 30; bev.xbutton.y = 40;
        XSendEvent(dpy, win, True, ButtonPressMask, &bev);
        XEvent wev{};
        wev.xbutton.type = ButtonPress;
        wev.xbutton.display = dpy;
        wev.xbutton.window = win;
        wev.xbutton.button = 4; // wheel up
        wev.xbutton.x = 30; wev.xbutton.y = 40;
        XSendEvent(dpy, win, True, ButtonPressMask, &wev);
        XResizeWindow(dpy, win, 800, 600);
        XFlush(dpy);
        bool sawKey = false, sawButton = false, sawWheel = false, sawResize = false;
        bool sawText = false;
        for (int i = 0; i < 200 && !(sawKey && sawButton && sawWheel && sawResize); ++i) {
            std::vector<Event> evs;
            window->pollEvents(evs);
            for (const Event& e : evs) {
                if (e.type == EventType::KeyDown && e.key == KeyCode::W) sawKey = true;
                if (e.type == EventType::TextInput && e.text == "w" &&
                    isValidUtf8(e.text)) sawText = true;
                if (e.type == EventType::MouseButtonDown &&
                    e.button == MouseButton::Left) sawButton = true;
                if (e.type == EventType::MouseWheel && e.deltaY > 0) sawWheel = true;
                if (e.type == EventType::WindowResize && e.width == 800 &&
                    e.height == 600) sawResize = true;
            }
            if (!(sawKey && sawButton && sawWheel && sawResize)) usleep(1000);
        }
        CHECK(sawKey, "x11 key press translated");
        CHECK(sawText, "x11 text input translated as utf8");
        CHECK(sawButton, "x11 mouse button translated");
        CHECK(sawWheel, "x11 wheel translated");
        CHECK(sawResize, "x11 resize translated");
        CHECK(window->width() == 800 && window->height() == 600, "x11 size updated");
    }
    window->requestClose();
    CHECK(!window->isOpen(), "x11 requestClose closes");
#endif
}


static void testPbrAndShadows() {
    // Orthographic projection (shadow camera): center -> NDC origin.
    Mat4 ortho = Mat4::orthographic(-5, 5, -5, 5, 0.1f, 20.0f);
    Vec4 oc = ortho * Vec4({0, 0, -10}, 1.0f);
    CHECK(near(oc.x, 0) && near(oc.y, 0) && oc.z > -1 && oc.z < 1,
          "orthographic center maps inside NDC");

    // Material demo scene: rough red, smooth blue, gold metal, chrome.
    Scene scene;
    int sphere = scene.addMesh(makeSphere(0.55f, 48, 32));
    int cube = scene.addMesh(makeCube(1.1f));
    int plane = scene.addMesh(makePlane(16.0f));
    Entity ground = scene.createEntity({0, -0.55f, -1.0f});
    scene.registry().add<MeshRenderer>(ground, {plane, {0.32f, 0.35f, 0.32f}, 0.95f, 0.0f});
    struct Ball { Vec3 pos; Vec3 color; float rough; float metal; };
    const Ball balls[] = {
        {{-2.4f, 0, 0}, {0.80f, 0.15f, 0.12f}, 0.90f, 0.0f},
        {{-0.8f, 0, 0}, {0.10f, 0.25f, 0.85f}, 0.15f, 0.0f},
        {{0.8f, 0, 0}, {1.00f, 0.71f, 0.29f}, 0.25f, 1.0f},
        {{2.4f, 0, 0}, {0.90f, 0.92f, 0.95f}, 0.05f, 1.0f},
    };
    for (const Ball& b : balls) {
        Entity e = scene.createEntity(b.pos);
        scene.registry().add<MeshRenderer>(e, {sphere, b.color, b.rough, b.metal});
    }
    Entity box = scene.createEntity({0, 1.35f, -1.6f});
    if (auto* tr = scene.registry().get<Transform>(box))
        tr->rotation = Quaternion::axisAngle({0, 1, 0}, radians(30));
    scene.registry().add<MeshRenderer>(box, {cube, {0.85f, 0.55f, 0.20f}, 0.4f, 0.0f});
    Entity sun = scene.createEntity();
    scene.registry().add<DirectionalLight>(sun, {{-0.55f, -1, -0.35f}, {1, 0.97f, 0.92f}, 1.25f});
    Entity cam = scene.createEntity({0, 1.9f, 7.5f});
    scene.registry().add<Camera>(cam, {55.0f, 0.1f, 100.0f, {0, 0.1f, 0}});

    SoftwareRenderer renderer;
    RenderStats pbrStats;
    Image pbr = renderer.render(scene, cam, 640, 480, &pbrStats, {});
    CHECK(pbrStats.shadowMapRendered, "pbr shadow map rendered");
    RenderSettings lambert;
    lambert.shading = ShadingModel::Lambert;
    Image lam = renderer.render(scene, cam, 640, 480, nullptr, lambert);
    std::size_t shadingDiff = 0;
    for (std::size_t i = 0; i < pbr.pixels.size(); ++i) {
        Vec3 d = pbr.pixels[i] - lam.pixels[i];
        if (std::fabs(d.x) + std::fabs(d.y) + std::fabs(d.z) > 0.1f) ++shadingDiff;
    }
    CHECK(shadingDiff > 1000, "pbr shading visibly differs from lambert");

    // Gold metal sphere (x ~ +0.8) must be tinted and not black;
    // chrome sphere must have a bright specular highlight somewhere.
    auto maxBrightness = [&](int x0, int x1, int y0, int y1) {
        float best = 0;
        for (int y = y0; y < y1; ++y)
            for (int x = x0; x < x1; ++x) {
                Vec3 c = pbr.at(x, y);
                best = std::max(best, std::max(c.x, std::max(c.y, c.z)));
            }
        return best;
    };
    Vec3 gold = pbr.at(408, 245);
    CHECK(gold.x > gold.z && gold.x > 0.2f, "gold metal tinted, not black");
    float chromeHi = maxBrightness(460, 560, 200, 300);
    float roughHi = maxBrightness(90, 200, 200, 300);
    CHECK(chromeHi > 0.9f, "chrome sphere specular highlight bright");
    CHECK(chromeHi >= roughHi, "smooth metal highlight >= rough dielectric");

    // Shadows: ground pixels must darken with shadows on vs off.
    RenderSettings noShadow;
    noShadow.shadows = false;
    Image unshadowed = renderer.render(scene, cam, 640, 480, nullptr, noShadow);
    std::size_t darkened = 0;
    for (int y = 240; y < 480; ++y) {
        for (int x = 0; x < 640; ++x) {
            Vec3 a = pbr.at(x, y), b = unshadowed.at(x, y);
            if (b.x - a.x > 0.05f && b.y - a.y > 0.05f) ++darkened;
        }
    }
    CHECK(darkened > 200, "shadow map darkens ground under spheres/cube");
    std::printf("pbr demo: shading diff %zu px, shadow-darkened %zu px\n",
                shadingDiff, darkened);
}

static void testHostAndPlay() {
    const char* disp = std::getenv("DISPLAY");
    bool haveDisplay = disp != nullptr && disp[0] != '\0';
#if !defined(ENGINE_HAS_X11)
    (void)haveDisplay;
    std::printf("skip: host/play tests (X11 not compiled)\n");
    return;
#else
    if (!haveDisplay) {
        std::printf("skip: host/play tests (no DISPLAY)\n");
        return;
    }
    std::string error;
    auto window = createWindow(WindowBackend::X11, {"TriForgeHostTest", 640, 480, true},
                               &error);
    CHECK(window != nullptr, "host test window created");
    if (!window) return;
    std::vector<Event> drain;
    window->pollEvents(drain);
    RendererHost host(*window);

    // CPU upload path: pattern round-trips, generation caching works.
    std::vector<std::uint8_t> pattern(4 * 2 * 4);
    for (std::size_t i = 0; i < pattern.size(); ++i)
        pattern[i] = static_cast<std::uint8_t>(i * 7 % 256);
    HostTexture uploaded = host.uploadCpuFrame(pattern.data(), 4, 2, 1);
    CHECK(uploaded.ok && uploaded.textureId != 0, "host cpu upload ok");
    CHECK(!uploaded.flipY, "host cpu texture no flip");
    CHECK(host.uploadCount() == 1, "host upload count 1");
    HostTexture cached = host.uploadCpuFrame(pattern.data(), 4, 2, 1);
    CHECK(cached.ok && cached.textureId == uploaded.textureId,
          "host same generation cached");
    CHECK(host.uploadCount() == 1, "host same generation no re-upload");
    std::vector<std::uint8_t> readback;
    CHECK(host.readTexture(uploaded, readback, &error), "host texture readback ok");
    CHECK(readback == pattern, "host uploaded pixels round-trip exactly");
    HostTexture gen2 = host.uploadCpuFrame(pattern.data(), 4, 2, 2);
    CHECK(gen2.ok && host.uploadCount() == 2, "host new generation re-uploads");
    HostTexture resized = host.uploadCpuFrame(pattern.data(), 2, 2, 3);
    CHECK(resized.ok && resized.width == 2 && host.uploadCount() == 3,
          "host upload resize reallocates");

    // Direct FBO path: render contract scene, center is cube, flipY set.
    SceneLoadResult loaded = loadSceneFile(SAMPLE_SCENE_PATH);
    CHECK(loaded.ok && loaded.cameraFound, "host fbo scene loads");
    HostTexture fbo = host.renderSceneToTexture(loaded.scene, loaded.camera, 320, 240);
    CHECK(fbo.ok && fbo.textureId != 0, "host fbo render ok");
    CHECK(fbo.flipY, "host fbo texture flipY");
    CHECK(host.fboRenderCount() == 1, "host fbo render count");
    CHECK(fbo.stats.shadowMapRendered, "host fbo shadow map rendered");
    std::vector<std::uint8_t> fboPixels;
    CHECK(host.readTexture(fbo, fboPixels, &error), "host fbo readback ok");
    if (fboPixels.size() == 320u * 240u * 4u) {
        const std::uint8_t* center = &fboPixels[(120 * 320 + 160) * 4];
        CHECK(center[0] > center[2] && center[0] > 64, "host fbo center pixel cube");
        const std::uint8_t* glBottom = &fboPixels[(2 * 320 + 160) * 4];
        CHECK(glBottom[1] >= glBottom[0], "host fbo bottom row is ground");
    }
    HostTexture fboSmall = host.renderSceneToTexture(loaded.scene, loaded.camera, 160, 120);
    CHECK(fboSmall.ok && fboSmall.width == 160, "host fbo resize reallocates");

    // Present path + play loop with synthetic input, fixed dt.
    GlRenderResult presented = host.presentScene(loaded.scene, loaded.camera);
    CHECK(presented.ok, "host presentScene ok");
    CHECK(host.present(&error), "host present swap ok");

    PlayOptions play;
    play.maxFrames = 30;
    play.fixedFrameDt = 1.0 / 60.0;
    Event keyDown;
    keyDown.type = EventType::KeyDown;
    keyDown.key = KeyCode::W;
    play.syntheticEvents.push_back({0, keyDown});
    PlayResult played = runPlayLoop(*window, loaded.scene, loaded.camera, play);
    if (!played.ok) std::printf("play error: %s\n", played.error.c_str());
    CHECK(played.ok, "play loop ok");
    CHECK(played.framesPresented == 30, "play loop presented exactly 30 frames");
    CHECK(played.updateSteps >= 28, "play loop fixed steps ran");
    CHECK(played.cameraEnd.z < played.cameraStart.z - 0.5f,
          "play synthetic W moved camera forward");
    CHECK(played.averageFps > 0 && played.averageFrameMs > 0,
          "play loop fps measured");
    std::printf("play: %d frames, avg %.1f fps, %.2f ms/frame, camera z %.2f -> %.2f\n",
                played.framesPresented, played.averageFps,
                played.averageFrameMs, static_cast<double>(played.cameraStart.z),
                static_cast<double>(played.cameraEnd.z));

    // Esc exits early.
    PlayOptions escPlay;
    escPlay.maxFrames = 100;
    escPlay.fixedFrameDt = 1.0 / 60.0;
    Event esc;
    esc.type = EventType::KeyDown;
    esc.key = KeyCode::Escape;
    escPlay.syntheticEvents.push_back({5, esc});
    PlayResult escResult = runPlayLoop(*window, loaded.scene, loaded.camera, escPlay);
    CHECK(escResult.exitedByUser, "play esc exits by user");
    CHECK(escResult.framesPresented == 5, "play esc presented 5 frames first");

    // Orbit camera play also presents.
    PlayOptions orbitPlay;
    orbitPlay.maxFrames = 10;
    orbitPlay.orbitCamera = true;
    orbitPlay.fixedFrameDt = 1.0 / 60.0;
    PlayResult orbitResult = runPlayLoop(*window, loaded.scene, loaded.camera, orbitPlay);
    CHECK(orbitResult.ok && orbitResult.framesPresented == 10,
          "play orbit camera presents frames");
    window->requestClose();
#endif
}

static void testTextInput() {
    // Enum stability: TextInput appended, existing values unchanged.
    CHECK(static_cast<int>(EventType::WindowClose) == 0, "text event enum base unchanged");
    CHECK(static_cast<int>(EventType::TouchUp) == 12, "text event enum touch unchanged");
    CHECK(static_cast<int>(EventType::TextInput) == 13, "text event enum appended");

    // UTF-8 validation: Slovak diacritics, emoji, invalid sequences.
    CHECK(isValidUtf8("hello"), "utf8 ascii valid");
    CHECK(isValidUtf8("\xc4\x8d\xc5\xa1\xc5\xbe\xc3\xa1\xc4\xbe"), "utf8 slovak valid");
    CHECK(isValidUtf8("\xf0\x9f\x8e\xae"), "utf8 emoji valid");
    CHECK(!isValidUtf8("\xc3\x28"), "utf8 bad continuation rejected");
    CHECK(!isValidUtf8("\xc0\x80"), "utf8 overlong rejected");
    CHECK(!isValidUtf8("\xed\xa0\x80"), "utf8 surrogate rejected");
    CHECK(!isValidUtf8("\xe2\x82"), "utf8 truncated rejected");

    // Synthetic injection round-trips multi-byte text verbatim.
    auto window = createWindow(WindowBackend::Headless, {"T", 320, 240, true});
    auto* headless = dynamic_cast<HeadlessWindow*>(window.get());
    std::string slovak = "\xc4\x8d\xc5\xa1\xc5\xbe\xc3\xa1\xc4\xbe \xe2\x82\xac";
    headless->injectText(slovak);
    headless->injectEvent(keyEvent(EventType::KeyDown, KeyCode::A));
    headless->injectText("x");
    std::vector<Event> events;
    window->pollEvents(events);
    CHECK(events.size() == 3, "text events polled with key events");
    CHECK(events[0].type == EventType::TextInput && events[0].text == slovak,
          "text multi-byte preserved verbatim");
    CHECK(events[1].type == EventType::KeyDown && events[1].key == KeyCode::A,
          "text key event unchanged");
    CHECK(events[2].type == EventType::TextInput && events[2].text == "x",
          "text second event preserved");

    // InputSystem accumulates text per frame, clears on beginFrame.
    InputSystem input;
    input.beginFrame();
    for (const Event& e : events) input.handleEvent(e);
    CHECK(input.textInput() == slovak + "x", "input text accumulates in order");
    CHECK(input.keyDown(KeyCode::A), "input key state unaffected by text");
    input.beginFrame();
    CHECK(input.textInput().empty(), "input text cleared next frame");
}

static void testShadowAcne() {
    // Grazing light, cube on a large ground plane (big shadow radius is
    // what made acne visible). Black ground + Lambert: any darkened pixel
    // is cube self-shadow acne; ground shadow measured separately.
    auto buildScene = [](Vec3 groundColor) {
        Scene scene;
        int cube = scene.addMesh(makeCube(1.0f));
        int plane = scene.addMesh(makePlane(12.0f));
        Entity ground = scene.createEntity({0, -0.5f, -2.0f});
        scene.registry().add<MeshRenderer>(ground, {plane, groundColor, 0.95f, 0.0f});
        Entity box = scene.createEntity({0, 0, 0});
        if (auto* tr = scene.registry().get<Transform>(box))
            tr->rotation = Quaternion::axisAngle({0, 1, 0}, radians(30));
        scene.registry().add<MeshRenderer>(box, {cube, {0.85f, 0.55f, 0.2f}, 0.5f, 0.0f});
        Entity sun = scene.createEntity();
        scene.registry().add<DirectionalLight>(
            sun, {{-0.9f, -0.35f, -0.25f}, {1, 0.97f, 0.92f}, 1.6f});
        Entity cam = scene.createEntity({0, 1.6f, 6.0f});
        scene.registry().add<Camera>(cam, {55.0f, 0.1f, 100.0f, {0, 0, 0}});
        return std::pair<Scene, Entity>{std::move(scene), cam};
    };
    auto darkened = [](const Image& on, const Image& off) {
        std::size_t n = 0;
        for (std::size_t i = 0; i < on.pixels.size(); ++i)
            if (off.pixels[i].x - on.pixels[i].x > 0.03f &&
                off.pixels[i].y - on.pixels[i].y > 0.03f) ++n;
        return n;
    };
    RenderSettings on;
    on.shading = ShadingModel::Lambert;
    RenderSettings off = on;
    off.shadows = false;
    SoftwareRenderer renderer;
    auto black = buildScene({0, 0, 0});
    std::size_t acne = darkened(
        renderer.render(black.first, black.second, 640, 480, nullptr, on),
        renderer.render(black.first, black.second, 640, 480, nullptr, off));
    CHECK(acne < 120, "shadow acne on lit cube face is minimal (software)");
    auto lit = buildScene({0.4f, 0.42f, 0.4f});
    std::size_t shadowPx = darkened(
        renderer.render(lit.first, lit.second, 640, 480, nullptr, on),
        renderer.render(lit.first, lit.second, 640, 480, nullptr, off));
    CHECK(shadowPx > 1500, "ground shadow still present at grazing light (software)");
    std::printf("shadow acne: software acne %zu px, shadow %zu px\n", acne, shadowPx);
#if defined(ENGINE_HAS_X11)
    const char* disp = std::getenv("DISPLAY");
    if (disp && disp[0]) {
        std::string error;
        auto window = createWindow(WindowBackend::X11, {"AcneTest", 640, 480, true}, &error);
        CHECK(window != nullptr, "shadow acne gl window");
        if (window) {
            std::vector<Event> drain;
            window->pollEvents(drain);
            GlRenderer gl;
            auto glOn = gl.render(*window, black.first, black.second, 640, 480, on);
            auto glOff = gl.render(*window, black.first, black.second, 640, 480, off);
            CHECK(glOn.ok && glOff.ok, "shadow acne gl renders");
            std::size_t glAcne = darkened(glOn.image, glOff.image);
            CHECK(glAcne < 120, "shadow acne on lit cube face is minimal (gl)");
            auto glLitOn = gl.render(*window, lit.first, lit.second, 640, 480, on);
            auto glLitOff = gl.render(*window, lit.first, lit.second, 640, 480, off);
            std::size_t glShadow = darkened(glLitOn.image, glLitOff.image);
            CHECK(glShadow > 1500, "ground shadow still present at grazing light (gl)");
            std::printf("shadow acne: gl acne %zu px, shadow %zu px\n", glAcne, glShadow);
            window->requestClose();
        }
    }
#endif
}

static Scene physicsGroundScene() {
    Scene scene;
    Entity ground = scene.createEntity({0, -0.5f, 0});
    Collider col;
    col.halfExtents = {10.0f, 0.5f, 10.0f};
    scene.registry().add<Collider>(ground, col);
    RigidBody body;
    body.isStatic = true;
    body.friction = 0.8f;
    scene.registry().add<RigidBody>(ground, body);
    return scene;
}

static void testPhysics() {
    // Sphere falls and rests at y = radius, then sleeps.
    {
        Scene scene = physicsGroundScene();
        Entity ball = scene.createEntity({0, 3.0f, 0});
        Collider col;
        col.shape = ColliderShape::Sphere;
        col.radius = 0.5f;
        scene.registry().add<Collider>(ball, col);
        RigidBody body;
        body.restitution = 0.3f;
        scene.registry().add<RigidBody>(ball, body);
        PhysicsWorld world;
        for (int i = 0; i < 600; ++i) world.step(scene, 1.0f / 60.0f);
        const Transform* tr = scene.registry().get<Transform>(ball);
        const RigidBody* rb = scene.registry().get<RigidBody>(ball);
        CHECK(near(tr->position.y, 0.5f, 0.02f), "physics sphere rests at radius height");
        CHECK(rb->velocity.length() < 0.05f, "physics sphere settled speed small");
        CHECK(rb->sleeping, "physics sphere sleeps at rest");
        CHECK(world.lastStats().bodies == 2, "physics body count");
        CHECK(world.lastStats().substeps >= 1, "physics substeps reported");
    }
    // Box stack: two boxes settle stacked, stable, no jitter explosion.
    {
        Scene scene = physicsGroundScene();
        Entity lower = scene.createEntity({0, 1.5f, 0});
        Entity upper = scene.createEntity({0.05f, 3.2f, 0});
        for (Entity e : {lower, upper}) {
            Collider col;
            col.halfExtents = {0.4f, 0.4f, 0.4f};
            scene.registry().add<Collider>(e, col);
            RigidBody body;
            body.friction = 0.7f;
            scene.registry().add<RigidBody>(e, body);
        }
        PhysicsWorld world;
        for (int i = 0; i < 600; ++i) world.step(scene, 1.0f / 60.0f);
        float ly = scene.registry().get<Transform>(lower)->position.y;
        float uy = scene.registry().get<Transform>(upper)->position.y;
        CHECK(near(ly, 0.4f, 0.03f), "physics lower box rests on ground");
        CHECK(near(uy, 1.2f, 0.05f), "physics upper box stacks on lower");
        CHECK(scene.registry().get<RigidBody>(upper)->velocity.length() < 0.1f,
              "physics stack stable");
    }
    // No tunneling: fast sphere toward ground.
    {
        Scene scene = physicsGroundScene();
        Entity ball = scene.createEntity({0, 2.0f, 0});
        Collider col;
        col.shape = ColliderShape::Sphere;
        col.radius = 0.3f;
        scene.registry().add<Collider>(ball, col);
        RigidBody body;
        body.velocity = {0, -20.0f, 0};
        body.restitution = 0.0f;
        scene.registry().add<RigidBody>(ball, body);
        PhysicsWorld world;
        float minY = 1e9f;
        for (int i = 0; i < 240; ++i) {
            world.step(scene, 1.0f / 60.0f);
            minY = std::min(minY, scene.registry().get<Transform>(ball)->position.y);
        }
        CHECK(minY > 0.2f, "physics fast sphere does not tunnel through ground");
        CHECK(near(scene.registry().get<Transform>(ball)->position.y, 0.3f, 0.03f),
              "physics fast sphere ends resting");
    }
    // Capsule rests on ground and is stopped by a wall.
    {
        Scene scene = physicsGroundScene();
        Entity wall = scene.createEntity({2.0f, 1.0f, 0});
        Collider wallCol;
        wallCol.halfExtents = {0.25f, 2.0f, 2.0f};
        scene.registry().add<Collider>(wall, wallCol);
        RigidBody wallBody;
        wallBody.isStatic = true;
        scene.registry().add<RigidBody>(wall, wallBody);
        Entity hero = scene.createEntity({0, 2.0f, 0});
        Collider cap;
        cap.shape = ColliderShape::Capsule;
        cap.radius = 0.35f;
        cap.halfHeight = 0.55f;
        scene.registry().add<Collider>(hero, cap);
        RigidBody body;
        body.velocity = {3.0f, 0, 0};
        body.friction = 0.1f;
        scene.registry().add<RigidBody>(hero, body);
        PhysicsWorld world;
        for (int i = 0; i < 600; ++i) world.step(scene, 1.0f / 60.0f);
        const Transform* tr = scene.registry().get<Transform>(hero);
        CHECK(near(tr->position.y, 0.9f, 0.03f), "physics capsule rests at halfHeight+radius");
        CHECK(tr->position.x < 1.45f && tr->position.x > 0.5f,
              "physics capsule stopped by wall");
    }
    // Determinism: identical runs give identical positions.
    {
        auto run = []() {
            Scene scene = physicsGroundScene();
            Entity ball = scene.createEntity({0.3f, 2.5f, -0.2f});
            Collider col;
            col.shape = ColliderShape::Sphere;
            col.radius = 0.45f;
            scene.registry().add<Collider>(ball, col);
            RigidBody body;
            body.velocity = {1.2f, 0, 0.4f};
            body.restitution = 0.6f;
            scene.registry().add<RigidBody>(ball, body);
            PhysicsWorld world;
            for (int i = 0; i < 300; ++i) world.step(scene, 1.0f / 60.0f);
            return scene.registry().get<Transform>(ball)->position;
        };
        Vec3 a = run(), b = run();
        CHECK(a.x == b.x && a.y == b.y && a.z == b.z, "physics deterministic");
    }
    // Impulse wakes and moves a sleeping body.
    {
        Scene scene = physicsGroundScene();
        Entity box = scene.createEntity({0, 0.4f, 0});
        Collider col;
        col.halfExtents = {0.4f, 0.4f, 0.4f};
        scene.registry().add<Collider>(box, col);
        RigidBody body;
        body.sleeping = true;
        scene.registry().add<RigidBody>(box, body);
        scene.registry().get<RigidBody>(box)->applyImpulse({2.0f, 3.0f, 0});
        CHECK(!scene.registry().get<RigidBody>(box)->sleeping,
              "physics impulse wakes body");
        PhysicsWorld world;
        for (int i = 0; i < 30; ++i) world.step(scene, 1.0f / 60.0f);
        CHECK(scene.registry().get<Transform>(box)->position.x > 0.3f,
              "physics impulse moves body");
    }
}

static void testParticles() {
    // Determinism + emission + death.
    auto runSim = []() {
        Scene scene;
        Entity e = scene.createEntity({0, 0, 0});
        ParticleEmitter emitter = makeFountainEmitter();
        scene.registry().add<ParticleEmitter>(e, emitter);
        ParticleSystem system(42);
        for (int i = 0; i < 120; ++i) system.update(scene, 1.0f / 60.0f);
        return system;
    };
    ParticleSystem a = runSim();
    ParticleSystem b = runSim();
    CHECK(a.aliveCount() > 50, "particles fountain alive after 2 s");
    CHECK(a.aliveCount() == b.aliveCount(), "particles deterministic count");
    bool identical = a.particles().size() == b.particles().size();
    for (std::size_t i = 0; identical && i < a.particles().size(); ++i)
        identical = a.particles()[i].position.x == b.particles()[i].position.x &&
                    a.particles()[i].position.y == b.particles()[i].position.y;
    CHECK(identical, "particles deterministic positions");
    CHECK(a.totalSpawned() >= 400, "particles spawned at emitter rate");

    // Burst, cap, lifetime death, lerp endpoints.
    {
        ParticleSystem system(7);
        ParticleEmitter emitter = makeSparksEmitter();
        emitter.maxParticles = 10;
        system.burst(1, {0, 0, 0}, emitter, 100);
        CHECK(system.aliveCount() == 10, "particles burst respects cap");
        for (int i = 0; i < 120; ++i) system.updateEmitter(1, {0, 0, 0}, emitter, 1.0f / 60.0f);
        // updateEmitter keeps emitting; stop emission and let them die.
        emitter.emitting = false;
        for (int i = 0; i < 240; ++i) system.updateEmitter(1, {0, 0, 0}, emitter, 1.0f / 60.0f);
        CHECK(system.aliveCount() == 0, "particles die after lifetime");
    }
    {
        Particle p;
        p.age = 0; p.lifetime = 2; p.startSize = 0.2f; p.endSize = 0.0f;
        p.startColor = {1, 0, 0}; p.endColor = {0, 0, 1};
        p.startAlpha = 1; p.endAlpha = 0;
        CHECK(near(p.size(), 0.2f) && near(p.alpha(), 1.0f), "particle lerp start");
        p.age = 1;
        CHECK(near(p.size(), 0.1f, 1e-5f) && near(p.color().x, 0.5f, 1e-5f),
              "particle lerp midpoint");
        p.age = 5;
        CHECK(near(p.size(), 0.0f) && near(p.alpha(), 0.0f), "particle lerp clamped end");
    }
    // Rendered billboards change pixels in both renderers.
    {
        Scene scene;
        int plane = scene.addMesh(makePlane(12.0f));
        Entity ground = scene.createEntity({0, -0.35f, -1.0f});
        scene.registry().add<MeshRenderer>(ground, {plane, {0.3f, 0.38f, 0.45f}, 0.9f, 0.0f});
        Entity fountain = scene.createEntity({0, 0.2f, -0.8f});
        ParticleEmitter cfg = makeFountainEmitter();
        cfg.startSize = 0.16f;
        cfg.endSize = 0.05f;
        scene.registry().add<ParticleEmitter>(fountain, cfg);
        Entity sun = scene.createEntity();
        scene.registry().add<DirectionalLight>(sun, {{-0.5f, -1, -0.35f}, {1, 0.97f, 0.92f}, 1.3f});
        Entity cam = scene.createEntity({0, 2.0f, 7.0f});
        scene.registry().add<Camera>(cam, {55.0f, 0.1f, 100.0f, {0, 0.8f, -0.8f}});
        ParticleSystem system(123);
        for (int i = 0; i < 90; ++i) system.update(scene, 1.0f / 60.0f);
        RenderSettings withParticles;
        withParticles.particles = &system;
        RenderSettings without;
        SoftwareRenderer renderer;
        RenderStats stats;
        Image imgOn = renderer.render(scene, cam, 640, 480, &stats, withParticles);
        Image imgOff = renderer.render(scene, cam, 640, 480, nullptr, without);
        CHECK(stats.particlesDrawn > 100, "particles drawn by software renderer");
        std::size_t diff = 0;
        for (std::size_t i = 0; i < imgOn.pixels.size(); ++i) {
            Vec3 d = imgOn.pixels[i] - imgOff.pixels[i];
            if (std::fabs(d.x) + std::fabs(d.y) + std::fabs(d.z) > 0.05f) ++diff;
        }
        CHECK(diff > 200, "particles visibly change software frame");
        std::printf("particles: alive %zu drawn %zu frame diff %zu px\n",
                    system.aliveCount(), stats.particlesDrawn, diff);
#if defined(ENGINE_HAS_X11)
        const char* disp = std::getenv("DISPLAY");
        if (disp && disp[0]) {
            std::string error;
            auto window = createWindow(WindowBackend::X11, {"ParticleTest", 640, 480, true}, &error);
            CHECK(window != nullptr, "particles gl window");
            if (window) {
                std::vector<Event> drain;
                window->pollEvents(drain);
                GlRenderer gl;
                auto glOn = gl.render(*window, scene, cam, 640, 480, withParticles);
                auto glOff = gl.render(*window, scene, cam, 640, 480, without);
                CHECK(glOn.ok && glOff.ok, "particles gl renders");
                CHECK(glOn.stats.particlesDrawn > 100, "particles drawn by gl renderer");
                std::size_t glDiff = 0;
                for (std::size_t i = 0; i < glOn.image.pixels.size(); ++i) {
                    Vec3 d = glOn.image.pixels[i] - glOff.image.pixels[i];
                    if (std::fabs(d.x) + std::fabs(d.y) + std::fabs(d.z) > 0.05f) ++glDiff;
                }
                CHECK(glDiff > 200, "particles visibly change gl frame");
                std::printf("particles gl: drawn %zu frame diff %zu px\n",
                            glOn.stats.particlesDrawn, glDiff);
                window->requestClose();
            }
        }
#endif
    }
}


static void testAudio() {
    // WAV roundtrip + format decoding.
    AudioClip tone = makeTone(440.0, 0.5, 44100, Waveform::Sine, 0.5);
    CHECK(tone.valid() && tone.frameCount() == 22050, "audio tone frames");
    AudioStats toneStats = measureAudio(tone);
    CHECK(toneStats.peak > 0.45 && toneStats.peak <= 0.5, "audio tone peak");
    CHECK(toneStats.rms > 0.30 && toneStats.rms < 0.38, "audio tone rms");
    std::vector<std::uint8_t> wav = encodeWavBytes(tone);
    AudioClip decoded; std::string error;
    CHECK(loadWavBytes(wav, decoded, error), "audio wav roundtrip loads");
    CHECK(decoded.sampleRate == 44100 && decoded.channels == 1 &&
          decoded.frameCount() == tone.frameCount(), "audio wav roundtrip shape");
    float maxErr = 0;
    for (std::size_t i = 0; i < tone.samples.size(); ++i)
        maxErr = std::max(maxErr, std::fabs(tone.samples[i] - decoded.samples[i]));
    CHECK(maxErr < 0.001f, "audio wav roundtrip quantization");
    // Hand-built 24-bit stereo + float32 WAVs.
    auto makeWav = [](int format, int bits, int channels,
                      const std::vector<std::uint8_t>& data) {
        std::vector<std::uint8_t> b;
        auto put32 = [&](std::uint32_t v) {
            for (int i = 0; i < 4; ++i) b.push_back(static_cast<std::uint8_t>(v >> (8 * i)));
        };
        auto put16 = [&](std::uint16_t v) {
            b.push_back(static_cast<std::uint8_t>(v));
            b.push_back(static_cast<std::uint8_t>(v >> 8));
        };
        auto tag = [&](const char* s) { for (int i = 0; i < 4; ++i) b.push_back(static_cast<std::uint8_t>(s[i])); };
        tag("RIFF"); put32(static_cast<std::uint32_t>(36 + data.size())); tag("WAVE");
        tag("fmt "); put32(16); put16(static_cast<std::uint16_t>(format));
        put16(static_cast<std::uint16_t>(channels)); put32(48000);
        put32(static_cast<std::uint32_t>(48000 * channels * bits / 8));
        put16(static_cast<std::uint16_t>(channels * bits / 8));
        put16(static_cast<std::uint16_t>(bits));
        tag("data"); put32(static_cast<std::uint32_t>(data.size()));
        b.insert(b.end(), data.begin(), data.end());
        return b;
    };
    {
        // 24-bit: max, min, half, zero (stereo frames)
        std::vector<std::uint8_t> data = {0xFF,0xFF,0x7F, 0x00,0x00,0x80,
                                          0x00,0x00,0x40, 0x00,0x00,0x00};
        AudioClip c;
        CHECK(loadWavBytes(makeWav(1, 24, 2, data), c, error), "audio wav 24-bit loads");
        CHECK(c.channels == 2 && c.frameCount() == 2, "audio wav 24-bit shape");
        CHECK(near(c.samples[0], 1.0f, 0.001f) && near(c.samples[1], -1.0f, 0.001f),
              "audio wav 24-bit extremes");
        CHECK(near(c.samples[2], 0.5f, 0.001f) && near(c.samples[3], 0.0f),
              "audio wav 24-bit mid/zero");
    }
    {
        std::vector<std::uint8_t> data;
        float vals[2] = {0.25f, -0.75f};
        const auto* bytes = reinterpret_cast<const std::uint8_t*>(vals);
        data.assign(bytes, bytes + sizeof(vals));
        AudioClip c;
        CHECK(loadWavBytes(makeWav(3, 32, 1, data), c, error), "audio wav float loads");
        CHECK(near(c.samples[0], 0.25f) && near(c.samples[1], -0.75f),
              "audio wav float values");
    }
    {
        AudioClip c; std::string err;
        CHECK(!loadWavBytes(makeWav(1, 16, 3, std::vector<std::uint8_t>(12, 0)), c, err),
              "audio wav 3 channels rejected");
        CHECK(!err.empty(), "audio wav rejection has reason");
        CHECK(!loadWavFile("no_such_file_xyz.wav", c, err), "audio wav missing file rejected");
    }
    // Synthesis determinism + bounds.
    AudioClip noiseA = makeNoise(0.25, 44100, 42, 0.5, 0.1);
    AudioClip noiseB = makeNoise(0.25, 44100, 42, 0.5, 0.1);
    CHECK(noiseA.samples == noiseB.samples, "audio noise deterministic");
    CHECK(measureAudio(noiseA).peak <= 0.5, "audio noise bounded");
    AudioClip chord = makeChord({261.63, 329.63, 392.0}, 0.5, 44100);
    CHECK(chord.valid() && measureAudio(chord).peak <= 1.0, "audio chord bounded");

    // Mixer: pan, pitch, loop, positional, master volume.
    {
        AudioEngine engine(44100);
        int id = engine.addClip(makeTone(440.0, 1.0, 44100, Waveform::Sine, 0.8, 0.0, 0.0));
        AudioPlayParams left; left.pan = -1.0f;
        engine.play(id, left);
        auto mix = engine.render(4410);
        double l = 0, r = 0;
        for (std::size_t i = 0; i < mix.size(); i += 2) {
            l = std::max(l, static_cast<double>(std::fabs(mix[i])));
            r = std::max(r, static_cast<double>(std::fabs(mix[i + 1])));
        }
        CHECK(l > 0.7 && r < 0.01, "audio mixer hard-left pan");
    }
    {
        AudioEngine engine(44100);
        int id = engine.addClip(makeTone(440.0, 0.2, 44100, Waveform::Sine, 0.8, 0.0, 0.0));
        AudioPlayParams fast; fast.pitch = 2.0f;
        engine.play(id, fast);
        engine.renderSeconds(0.15);
        CHECK(engine.activeVoices() == 0, "audio mixer pitch 2 finishes early");
        AudioPlayParams loop; loop.loop = true;
        engine.play(id, loop);
        auto mix = engine.renderSeconds(1.0);
        CHECK(engine.activeVoices() == 1, "audio mixer loop stays alive");
        CHECK(measureAudio(mix, 2).peak > 0.3, "audio mixer loop audible");
        engine.stopAll();
        CHECK(engine.activeVoices() == 0, "audio mixer stopAll");
    }
    {
        AudioEngine engine(44100);
        int id = engine.addClip(makeTone(440.0, 1.0, 44100, Waveform::Sine, 0.8, 0.0, 0.0));
        engine.setListenerPosition({0, 0, 0});
        engine.setListenerOrientation({0, 0, -1}, {0, 1, 0});
        AudioPlayParams nearP; nearP.positional = true; nearP.position = {0, 0, -1};
        engine.play(id, nearP);
        double nearPeak = measureAudio(engine.render(4410), 2).peak;
        engine.stopAll();
        AudioPlayParams farP; farP.positional = true; farP.position = {0, 0, -30};
        farP.maxDistance = 50.0f;
        engine.play(id, farP);
        double farPeak = measureAudio(engine.render(4410), 2).peak;
        CHECK(nearPeak > farPeak * 5.0, "audio positional attenuation");
        engine.stopAll();
        AudioPlayParams rightP; rightP.positional = true; rightP.position = {5, 0, 0};
        engine.play(id, rightP);
        auto mix = engine.render(4410);
        double l = 0, r = 0;
        for (std::size_t i = 0; i < mix.size(); i += 2) {
            l = std::max(l, static_cast<double>(std::fabs(mix[i])));
            r = std::max(r, static_cast<double>(std::fabs(mix[i + 1])));
        }
        CHECK(r > l, "audio positional pan right");
    }
    // Scene mix: sources advance, non-loop ends, deterministic.
    {
        auto build = []() {
            Scene scene;
            Entity listener = scene.createEntity({0, 0, 0});
            scene.registry().add<AudioListener>(listener, {1.0f});
            Entity src = scene.createEntity({0, 0, -2});
            AudioSource s; s.clipId = 0; s.playing = true; s.positional = true;
            scene.registry().add<AudioSource>(src, s);
            return scene;
        };
        AudioEngine e1(44100), e2(44100);
        e1.addClip(makeTone(330.0, 0.3, 44100, Waveform::Sine, 0.6));
        e2.addClip(makeTone(330.0, 0.3, 44100, Waveform::Sine, 0.6));
        Scene s1 = build(), s2 = build();
        auto m1 = e1.mixScene(s1, 0.5);
        auto m2 = e2.mixScene(s2, 0.5);
        CHECK(m1 == m2, "audio mixScene deterministic");
        CHECK(measureAudio(m1, 2).peak > 0.05, "audio mixScene audible");
        bool ended = false;
        s1.registry().each<AudioSource>([&](Entity, AudioSource& s) {
            ended = !s.playing && s.positionSeconds >= 0.29;
        });
        CHECK(ended, "audio mixScene source ends");
    }
    AudioOutputStatus probe = probeAudioOutput();
    CHECK(!probe.status.empty(), "audio output probe reports status");
    std::printf("audio: probe alsa=%d device=%d (%s)\n",
                probe.alsaLibraryPresent ? 1 : 0,
                probe.deviceAvailable ? 1 : 0, probe.status.c_str());
}

static void testAnimation() {
    Vec3Track track;
    track.times = {0.0f, 1.0f, 2.0f};
    track.values = {{0, 0, 0}, {2, 4, 6}, {2, 4, 10}};
    CHECK(nearVec(track.sample(0.5f), {1, 2, 3}), "anim linear midpoint");
    CHECK(nearVec(track.sample(-1.0f), {0, 0, 0}), "anim clamp before");
    CHECK(nearVec(track.sample(99.0f), {2, 4, 10}), "anim clamp after");
    track.interpolation = Interpolation::Step;
    CHECK(nearVec(track.sample(0.99f), {0, 0, 0}), "anim step holds");
    CHECK(nearVec(track.sample(1.0f), {2, 4, 6}), "anim step jumps at key");
    track.interpolation = Interpolation::SmoothStep;
    Vec3 smooth = track.sample(0.25f);
    CHECK(smooth.x > 0.2f && smooth.x < 0.45f, "anim smoothstep eased");
    FloatTrack ft; ft.times = {0, 1}; ft.values = {0, 10};
    CHECK(near(ft.sample(0.5f), 5.0f), "anim float track");
    QuatTrack qt;
    qt.times = {0, 1};
    qt.values = {Quaternion::identity(),
                 Quaternion::axisAngle({0, 1, 0}, radians(90))};
    Vec3 mid = qt.sample(0.5f).rotate({1, 0, 0});
    CHECK(nearVec(mid, {0.7071f, 0, -0.7071f}, 1e-4f), "anim slerp midpoint");

    AnimationClip clip;
    clip.name = "move";
    clip.position.times = {0, 2};
    clip.position.values = {{0, 0, 0}, {4, 0, 0}};
    CHECK(near(clip.effectiveDuration(), 2.0f), "anim clip duration");
    CHECK(near(clip.wrappedTime(2.0f, LoopMode::Loop), 0.0f), "anim loop wraps");
    CHECK(near(clip.wrappedTime(3.0f, LoopMode::PingPong), 1.0f), "anim pingpong");
    CHECK(near(clip.wrappedTime(99.0f, LoopMode::Once), 2.0f), "anim once clamps");
    CHECK(nearVec(clip.sample(1.0f, LoopMode::Loop).position, {2, 0, 0}),
          "anim clip sample");

    // Player update + crossfade.
    Scene scene;
    Entity e = scene.createEntity({0, 0, 0});
    AnimationSystem system;
    int a = system.addClip(clip);
    AnimationClip other;
    other.name = "other";
    other.position.times = {0, 2};
    other.position.values = {{10, 0, 0}, {10, 0, 0}};
    int b = system.addClip(other);
    AnimationPlayer player; player.clipId = a;
    scene.registry().add<AnimationPlayer>(e, player);
    system.update(scene, 1.0f);
    CHECK(near(scene.registry().get<Transform>(e)->position.x, 2.0f, 1e-4f),
          "anim player moves transform");
    auto* p = scene.registry().get<AnimationPlayer>(e);
    startCrossfade(*p, b, 1.0f);
    system.update(scene, 0.5f);
    float midX = scene.registry().get<Transform>(e)->position.x;
    CHECK(midX > 2.5f && midX < 9.5f, "anim crossfade midpoint blends");
    system.update(scene, 0.6f);
    CHECK(near(scene.registry().get<Transform>(e)->position.x, 10.0f, 0.01f),
          "anim crossfade completes");
    p = scene.registry().get<AnimationPlayer>(e);
    p->playing = false;
    Vec3 before = scene.registry().get<Transform>(e)->position;
    system.update(scene, 1.0f);
    CHECK(nearVec(scene.registry().get<Transform>(e)->position, before),
          "anim paused untouched");
    // Helpers.
    CHECK(makeBounceClip(2.0f, 1.0f).sample(0.5f, LoopMode::Once).position.y > 1.5f,
          "anim bounce apex");
    Vec3 spun = makeSpinClip(2.0f, 1.0f).sample(0.5f, LoopMode::Once)
                    .rotation.rotate({1, 0, 0});
    CHECK(nearVec(spun, {0, 0, -1}, 1e-3f), "anim spin quarter turn");
    CHECK(nearVec(makeOrbitClip(3.0f, 1.0f, 4.0f).sample(0.0f, LoopMode::Loop).position,
                  {3, 1, 0}, 1e-4f), "anim orbit start");

    // glTF animation import: TRS channels, LINEAR + STEP, CUBICSPLINE warn.
    {
        std::vector<float> buffer;
        // times, translations, rotations(xyzw), scales
        float times[2] = {0.0f, 1.0f};
        float trans[6] = {0, 0, 0, 2, 1, 0};
        float rots[8] = {0, 0, 0, 1, 0, 0.70710678f, 0, 0.70710678f};
        float scales[6] = {1, 1, 1, 2, 2, 2};
        auto append = [&](const float* v, std::size_t n) {
            buffer.insert(buffer.end(), v, v + n);
        };
        append(times, 2); append(trans, 6); append(rots, 8); append(scales, 6);
        const auto* raw = reinterpret_cast<const std::uint8_t*>(buffer.data());
        std::size_t rawSize = buffer.size() * sizeof(float);
        const char* b64chars =
            "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
        std::string b64;
        for (std::size_t i = 0; i < rawSize; i += 3) {
            std::uint32_t v = static_cast<std::uint32_t>(raw[i]) << 16;
            int remain = static_cast<int>(rawSize - i);
            if (remain > 1) v |= static_cast<std::uint32_t>(raw[i + 1]) << 8;
            if (remain > 2) v |= raw[i + 2];
            b64 += b64chars[(v >> 18) & 63];
            b64 += b64chars[(v >> 12) & 63];
            b64 += remain > 1 ? b64chars[(v >> 6) & 63] : '=';
            b64 += remain > 2 ? b64chars[v & 63] : '=';
        }
        auto view = [](int off, int len) {
            return "{\"buffer\":0,\"byteOffset\":" + std::to_string(off) +
                   ",\"byteLength\":" + std::to_string(len) + "}";
        };
        std::string json =
            "{\"asset\":{\"version\":\"2.0\"},\"scene\":0,"
            "\"scenes\":[{\"nodes\":[0]}],\"nodes\":[{\"name\":\"hero\"}],"
            "\"buffers\":[{\"byteLength\":" + std::to_string(rawSize) +
            ",\"uri\":\"data:application/octet-stream;base64," + b64 + "\"}],"
            "\"bufferViews\":[" + view(0, 8) + "," + view(8, 24) + "," +
            view(32, 32) + "," + view(64, 24) + "],"
            "\"accessors\":["
            "{\"bufferView\":0,\"componentType\":5126,\"count\":2,\"type\":\"SCALAR\"},"
            "{\"bufferView\":1,\"componentType\":5126,\"count\":2,\"type\":\"VEC3\"},"
            "{\"bufferView\":2,\"componentType\":5126,\"count\":2,\"type\":\"VEC4\"},"
            "{\"bufferView\":3,\"componentType\":5126,\"count\":2,\"type\":\"VEC3\"}],"
            "\"animations\":[{\"name\":\"heroAnim\",\"samplers\":["
            "{\"input\":0,\"output\":1,\"interpolation\":\"LINEAR\"},"
            "{\"input\":0,\"output\":2,\"interpolation\":\"LINEAR\"},"
            "{\"input\":0,\"output\":3,\"interpolation\":\"STEP\"},"
            "{\"input\":0,\"output\":1,\"interpolation\":\"CUBICSPLINE\"}],"
            "\"channels\":["
            "{\"sampler\":0,\"target\":{\"node\":0,\"path\":\"translation\"}},"
            "{\"sampler\":1,\"target\":{\"node\":0,\"path\":\"rotation\"}},"
            "{\"sampler\":2,\"target\":{\"node\":0,\"path\":\"scale\"}},"
            "{\"sampler\":3,\"target\":{\"node\":0,\"path\":\"translation\"}}]}]}";
        Scene gltfScene;
        GltfLoadResult res = loadGltfJson(json, "", gltfScene);
        CHECK(res.ok, "anim gltf loads");
        CHECK(res.animations.size() == 1, "anim gltf one clip per node");
        if (!res.animations.empty()) {
            const AnimationClip& c = res.animations[0];
            CHECK(c.target != kInvalidEntity, "anim gltf target set");
            CHECK(near(c.duration, 1.0f), "anim gltf duration");
            AnimationPose pose = c.sample(0.5f, LoopMode::Once);
            CHECK(nearVec(pose.position, {1, 0.5f, 0}, 1e-4f),
                  "anim gltf translation midpoint");
            CHECK(nearVec(pose.scale, {1, 1, 1}), "anim gltf step scale holds");
            Vec3 rotated = pose.rotation.rotate({1, 0, 0});
            CHECK(rotated.z < -0.6f, "anim gltf rotation midpoint");
        }
        bool warned = false;
        for (const auto& w : res.warnings)
            if (w.find("CUBICSPLINE") != std::string::npos) warned = true;
        CHECK(warned, "anim gltf cubicspline warned");
    }
}

static void testTerrain() {
    Heightmap hm = makeProceduralHeightmap(97, 40.0f, 4.0f, 3, 4);
    CHECK(hm.valid(), "terrain procedural valid");
    CHECK(hm.minHeight() >= 0.0f && hm.maxHeight() <= 4.0f &&
          hm.maxHeight() > 1.0f, "terrain height range");
    CHECK(near(hm.sampleHeight(-20.0f, -20.0f), 0.0f, 1e-5f),
          "terrain rim falloff zero");
    Heightmap hm2 = makeProceduralHeightmap(97, 40.0f, 4.0f, 3, 4);
    CHECK(hm.heights == hm2.heights, "terrain deterministic");
    Heightmap hm3 = makeProceduralHeightmap(97, 40.0f, 4.0f, 4, 4);
    CHECK(hm.heights != hm3.heights, "terrain seed changes shape");
    // Ramp: exact bilinear + normal.
    Heightmap ramp;
    ramp.width = 3; ramp.depth = 3; ramp.sizeX = 2; ramp.sizeZ = 2;
    ramp.heights = {0, 0.5f, 1, 0, 0.5f, 1, 0, 0.5f, 1}; // h = 0.5*(x+1)
    CHECK(near(ramp.sampleHeight(0.0f, 0.0f), 0.5f), "terrain bilinear center");
    CHECK(near(ramp.sampleHeight(0.5f, 0.0f), 0.75f), "terrain bilinear mid");
    Vec3 n = ramp.sampleNormal(0.0f, 0.0f);
    CHECK(near(n.x, -0.4472f, 1e-3f) && near(n.y, 0.8944f, 1e-3f),
          "terrain normal ramp");
    CHECK(near(ramp.sampleHeight(100.0f, 0.0f), 1.0f), "terrain clamp outside");
    // Mesh: counts, up-facing, colors, LOD.
    Mesh mesh = makeTerrainMesh(hm, 1);
    CHECK(mesh.vertices.size() == 97u * 97u, "terrain mesh verts");
    CHECK(mesh.triangleCount() == 96u * 96u * 2u, "terrain mesh tris");
    bool allUp = true, colorsOk = true;
    for (std::size_t i = 0; i + 2 < mesh.indices.size(); i += 3) {
        Vec3 a = mesh.vertices[mesh.indices[i]].position;
        Vec3 b = mesh.vertices[mesh.indices[i + 1]].position;
        Vec3 c = mesh.vertices[mesh.indices[i + 2]].position;
        if ((b - a).cross(c - a).y <= 0) allUp = false;
    }
    for (const Vertex& v : mesh.vertices) {
        if (v.color.x < 0 || v.color.x > 1 || v.color.y < 0 || v.color.y > 1 ||
            v.color.z < 0 || v.color.z > 1) colorsOk = false;
        if (std::fabs(v.normal.length() - 1.0f) > 1e-3f) colorsOk = false;
    }
    CHECK(allUp, "terrain triangles face up");
    CHECK(colorsOk, "terrain vertex colors + unit normals");
    Mesh lod = makeTerrainMesh(hm, 4);
    CHECK(lod.vertices.size() == 25u * 25u, "terrain lod decimates");
    CHECK(near(lod.vertices.back().position.x, 20.0f) &&
          near(lod.vertices.back().position.z, 20.0f), "terrain lod keeps rim");
    // Image heightmap.
    TextureImage img;
    img.width = 2; img.height = 2;
    img.rgba = {0,0,0,255, 255,255,255,255, 255,0,0,255, 0,255,0,255};
    Heightmap fromImg = heightmapFromImage(img, 10.0f, 8.0f);
    CHECK(fromImg.valid() && near(fromImg.maxHeight(), 8.0f, 0.01f) &&
          near(fromImg.minHeight(), 0.0f, 0.01f), "terrain from image range");
    // Collision resolve.
    Vec3 pos{0, hm.sampleHeight(0, 0) - 0.2f, 0};
    float vy = -3.0f;
    CHECK(resolveTerrainCollision(hm, pos, 0.5f, vy), "terrain collision grounded");
    CHECK(near(pos.y, hm.sampleHeight(0, 0) + 0.5f, 1e-4f) && vy == 0.0f,
          "terrain collision pushes up");
    Vec3 air{0, hm.sampleHeight(0, 0) + 5.0f, 0};
    float vy2 = -1.0f;
    CHECK(!resolveTerrainCollision(hm, air, 0.5f, vy2), "terrain airborne not grounded");
    // Rendered terrain differs from flat + vertex colors visible (software).
    Scene scene;
    int terrainId = scene.addMesh(makeTerrainMesh(hm, 2));
    Entity land = scene.createEntity({0, -1.0f, -8.0f});
    scene.registry().add<MeshRenderer>(land, {terrainId, {1, 1, 1}, 0.95f, 0.0f});
    Entity sun = scene.createEntity();
    scene.registry().add<DirectionalLight>(sun, {{-0.5f, -1, -0.35f}, {1, 0.97f, 0.92f}, 1.6f});
    Entity cam = scene.createEntity({0, 5.0f, 8.0f});
    scene.registry().add<Camera>(cam, {55.0f, 0.1f, 200.0f, {0, 0, -8.0f}});
    SoftwareRenderer renderer;
    RenderStats stats;
    Image frame = renderer.render(scene, cam, 320, 240, &stats);
    CHECK(stats.trianglesDrawn > 1000, "terrain renders triangles");
    std::size_t greenish = 0;
    for (Vec3 px : frame.pixels)
        if (px.y > px.x && px.y > px.z) ++greenish;
    CHECK(greenish > 1000, "terrain vertex colors visible");
    std::printf("terrain: heights %.2f..%.2f tris drawn %zu green px %zu\n",
                hm.minHeight(), hm.maxHeight(), stats.trianglesDrawn, greenish);
#if defined(ENGINE_HAS_X11)
    const char* disp = std::getenv("DISPLAY");
    if (disp && disp[0]) {
        std::string error;
        auto window = createWindow(WindowBackend::X11, {"TerrainTest", 320, 240, true}, &error);
        CHECK(window != nullptr, "terrain gl window");
        if (window) {
            std::vector<Event> drain;
            window->pollEvents(drain);
            GlRenderer gl;
            auto glFrame = gl.render(*window, scene, cam, 320, 240);
            CHECK(glFrame.ok, "terrain gl renders");
            std::size_t glGreen = 0;
            for (Vec3 px : glFrame.image.pixels)
                if (px.y > px.x && px.y > px.z) ++glGreen;
            CHECK(glGreen > 1000, "terrain gl vertex colors visible");
            std::printf("terrain gl: tris %zu green px %zu\n",
                        glFrame.stats.trianglesDrawn, glGreen);
            window->requestClose();
        }
    }
#endif
}


// ---- v0.8: scripting, sample game, culling/LOD/instancing -----------------
static void testScripting() {
    Scene scene;
    Entity e = scene.createEntity({0, 0, 0});
    ScriptComponent sc;
    sc.name = "mover";
    sc.source =
        "let speed = .5e1 - 3.;\n"
        "fn fib(n) { if (n < 2) { return n; } return fib(n-1) + fib(n-2); }\n"
        "fn onStart() { print(\"fib=\" + str(fib(10))); }\n"
        "fn onUpdate(dt) { move(speed * dt, 0, 0); rotateY(90 * dt); }\n"
        "fn onCollision(other) { print(\"hit \" + str(other)); }\n";
    scene.registry().add<ScriptComponent>(e, sc);
    ScriptSystem scripts;
    std::vector<std::string> log;
    ScriptHost host; host.dt = 0.5f; host.time = 0.5f; host.log = &log;
    ScriptStats st = scripts.update(scene, host);
    CHECK(st.errors == 0 && st.scriptsRun == 1, "script runs");
    CHECK(!log.empty() && log[0] == "fib=55", "script fib + print");
    const Transform* tr = scene.registry().get<Transform>(e);
    CHECK(tr && near(tr->position.x, 1.0f), "script move in onUpdate");
    scripts.update(scene, host);
    tr = scene.registry().get<Transform>(e);
    CHECK(tr && near(tr->position.x, 2.0f), "script persistent globals/frame 2");
    CHECK(scripts.callCollision(scene, e, 42, host), "script collision callback");
    CHECK(log.size() >= 2 && log.back() == "hit 42", "script collision arg");

    // Budget sandbox + error line numbers; sibling unaffected.
    Scene s2;
    Entity bad = s2.createEntity();
    ScriptComponent loop; loop.name = "loop"; loop.instructionBudget = 5000;
    loop.source = "fn onUpdate(dt) { while (true) { let x = 1; } }\n";
    s2.registry().add<ScriptComponent>(bad, loop);
    Entity good = s2.createEntity();
    ScriptComponent ok; ok.name = "ok";
    ok.source = "fn onUpdate(dt) { move(1, 0, 0); }\n";
    s2.registry().add<ScriptComponent>(good, ok);
    Entity parseBad = s2.createEntity();
    ScriptComponent pb; pb.name = "pb"; pb.source = "let x = ;\n";
    s2.registry().add<ScriptComponent>(parseBad, pb);
    ScriptSystem sys2; ScriptHost h2; h2.dt = 0.016f;
    ScriptStats st2 = sys2.update(s2, h2);
    CHECK(st2.errors == 2, "script budget+parse errors counted");
    const ScriptComponent* badC = s2.registry().get<ScriptComponent>(bad);
    CHECK(badC && badC->failed && badC->lastError.find("budget") != std::string::npos,
          "script budget error latched");
    const Transform* goodTr = s2.registry().get<Transform>(good);
    CHECK(goodTr && near(goodTr->position.x, 1.0f), "script sibling unaffected");
    const ScriptComponent* pbC = s2.registry().get<ScriptComponent>(parseBad);
    CHECK(pbC && pbC->lastError.find("line 1") != std::string::npos,
          "script parse error line number");
    std::printf("script: fib log '%s', budget error '%s'\n",
                log.empty() ? "" : log[0].c_str(),
                badC ? badC->lastError.c_str() : "");
}

static void testGameAndHud() {
    CHECK(hudTextWidth("ORBS 0/8", 2) > 0, "hud text width");
    Image img(200, 60);
    drawHudPanel(img, 0, 0, 200, 60, {0, 0, 0}, 1.0f);
    drawHudText(img, 4, 4, "SCORE 8", 2, {1, 1, 1});
    std::size_t lit = 0;
    for (Vec3 px : img.pixels) if (px.x > 0.5f) ++lit;
    CHECK(lit > 50, "hud text draws pixels");

    OrbCollectorGame game(42);
    CHECK(game.state() == GameState::Start && game.totalOrbs() == 8, "game start state");
    Image startFrame = game.render(320, 240);
    CHECK(startFrame.width == 320 && game.lastRenderStats().trianglesDrawn > 1000,
          "game start frame renders");
    GameInput start; start.start = true;
    game.update(1.0f / 60.0f, start);
    CHECK(game.state() == GameState::Playing, "game starts");
    // Scripted steering to nearest uncollected orb until won (bounded).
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
    CHECK(game.score() >= 1, "game collects at least one orb");
    CHECK(game.state() == GameState::Won && game.score() == game.totalOrbs(),
          "game win reachable by scripted steering");
    CHECK(game.soundsPlayed() > 0, "game pickup sounds counted");
    CHECK(game.particles().totalSpawned() > 0, "game particle bursts spawned");
    Image wonFrame = game.render(320, 240);
    std::size_t diff = 0;
    for (std::size_t i = 0; i < startFrame.pixels.size(); ++i)
        if ((startFrame.pixels[i] - wonFrame.pixels[i]).length() > 0.05f) ++diff;
    CHECK(diff > 1000, "game won frame differs (HUD/state)");
    std::printf("game: won in %d steps score %d/%d timeLeft %.1f sounds %zu particles %zu\n",
                steps, game.score(), game.totalOrbs(), game.timeLeft(),
                game.soundsPlayed(), game.particles().totalSpawned());

    OrbCollectorGame timed(7);
    timed.setTimeLimit(0.5f);
    timed.update(1.0f / 60.0f, start);
    for (int i = 0; i < 120 && timed.state() == GameState::Playing; ++i)
        timed.update(1.0f / 60.0f, GameInput{});
    CHECK(timed.state() == GameState::Lost, "game timer expiry loses");
}

static void testCullingLodInstancing() {
    Scene scene;
    int cube = scene.addMesh(makeCube(1.0f));
    for (int i = 0; i < 50; ++i)
        scene.registry().add<MeshRenderer>(
            scene.createEntity({-5.0f + (i % 10), (i / 10) * 1.5f - 3.0f, -12.0f}),
            {cube, {0.8f, 0.3f, 0.2f}, 0.5f, 0.0f});
    for (int i = 0; i < 50; ++i)
        scene.registry().add<MeshRenderer>(
            scene.createEntity({-5.0f + (i % 10), 0.0f, 12.0f}),
            {cube, {0.8f, 0.3f, 0.2f}, 0.5f, 0.0f});
    Entity sun = scene.createEntity();
    scene.registry().add<DirectionalLight>(sun, {{-0.5f, -1, -0.35f}, {1, 1, 1}, 1.4f});
    Entity cam = scene.createEntity({0, 0, 0});
    scene.registry().add<Camera>(cam, {60.0f, 0.1f, 100.0f, {0, 0, -1.0f}});
    SoftwareRenderer renderer;
    RenderStats on, off;
    Image a = renderer.render(scene, cam, 320, 240, &on);
    RenderSettings noCull; noCull.frustumCulling = false;
    Image b = renderer.render(scene, cam, 320, 240, &off, noCull);
    CHECK(on.entitiesCulled == 50 && on.trianglesCulled == 600,
          "frustum culling counts behind-camera entities");
    CHECK(off.entitiesCulled == 0, "culling toggle off");
    std::size_t diff = 0;
    for (std::size_t i = 0; i < a.pixels.size(); ++i)
        if ((a.pixels[i] - b.pixels[i]).length() > 1e-6f) ++diff;
    CHECK(diff == 0, "culling does not change frame");
    CHECK(on.drawCalls == on.entitiesDrawn, "software drawCalls == drawn");

    // LOD: far sphere swaps to cube LOD mesh.
    Scene lodScene;
    int sphere = lodScene.addMesh(makeSphere(0.5f, 24, 16)); // 768 tris
    int lodCube = lodScene.addMesh(makeCube(1.0f));          // 12 tris
    Entity ball = lodScene.createEntity({0, 0, -30.0f});
    MeshRenderer mr{sphere, {0.2f, 0.4f, 0.9f}, 0.4f, 0.0f};
    mr.lodMeshId = lodCube; mr.lodDistance = 10.0f;
    lodScene.registry().add<MeshRenderer>(ball, mr);
    Entity sun2 = lodScene.createEntity();
    lodScene.registry().add<DirectionalLight>(sun2, {{-0.5f, -1, -0.35f}, {1, 1, 1}, 1.4f});
    Entity cam2 = lodScene.createEntity({0, 0, 0});
    lodScene.registry().add<Camera>(cam2, {60.0f, 0.1f, 100.0f, {0, 0, -1.0f}});
    RenderStats lodStats, fullStats;
    renderer.render(lodScene, cam2, 160, 120, &lodStats);
    RenderSettings scaled; scaled.lodDistanceScale = 4.0f;
    renderer.render(lodScene, cam2, 160, 120, &fullStats, scaled);
    CHECK(lodStats.trianglesSubmitted == 12, "LOD mesh used beyond distance");
    CHECK(fullStats.trianglesSubmitted == 768, "LOD distance scale keeps full mesh");
    std::printf("culling: culled %zu entities %zu tris; lod tris %zu vs full %zu\n",
                on.entitiesCulled, on.trianglesCulled,
                lodStats.trianglesSubmitted, fullStats.trianglesSubmitted);
#if defined(ENGINE_HAS_X11)
    const char* disp = std::getenv("DISPLAY");
    if (disp && disp[0]) {
        std::string error;
        auto window = createWindow(WindowBackend::X11, {"CullTest", 320, 240, true}, &error);
        CHECK(window != nullptr, "instancing gl window");
        if (window) {
            std::vector<Event> drain; window->pollEvents(drain);
            GlRenderer gl;
            auto inst = gl.render(*window, scene, cam, 320, 240);
            RenderSettings noInst; noInst.instancing = false;
            auto single = gl.render(*window, scene, cam, 320, 240, noInst);
            CHECK(inst.ok && single.ok, "gl instanced + single render");
            CHECK(inst.stats.entitiesCulled == 50, "gl frustum culling");
            CHECK(inst.stats.drawCalls == 1 && inst.stats.instancedDrawCalls == 1 &&
                  inst.stats.instancesDrawn == 50, "gl instancing collapses draw calls");
            CHECK(single.stats.drawCalls == 50, "gl no-instancing draw calls");
            std::size_t gdiff = 0;
            for (std::size_t i = 0; i < inst.image.pixels.size(); ++i)
                if ((inst.image.pixels[i] - single.image.pixels[i]).length() > 0.02f) ++gdiff;
            CHECK(gdiff == 0, "gl instanced frame matches single-draw frame");
            std::printf("gl instancing: drawCalls %zu (instanced) vs %zu (single), culled %zu\n",
                        inst.stats.drawCalls, single.stats.drawCalls,
                        inst.stats.entitiesCulled);
            // presentImage HUD blit path.
            Image hud(64, 48);
            drawHudPanel(hud, 0, 0, 64, 48, {0.1f, 0.1f, 0.3f}, 1.0f);
            drawHudText(hud, 4, 4, "HUD", 2, {1, 1, 1});
            std::string perr;
            CHECK(gl.presentImage(*window, hud, &perr), "gl presentImage HUD blit");
            window->requestClose();
        }
    }
#endif
}


// Contract v2 completion (v0.9): particles/terrain/audio/animation/script
// components + emissive material, strict validation, full sample simulates.
static void testContractV2Full() {
    SceneLoadResult full = loadSceneFile(std::string(SAMPLES_DIR) +
                                         "/full-v2.tfscene.json");
    CHECK(full.ok && full.warnings.empty(), "v2 full sample loads, no warnings");
    CHECK(full.entityCount == 13 && full.lightCount == 2, "v2 full counts");
    CHECK(full.physicsBodyCount == 2 && full.particleEmitterCount == 1 &&
              full.terrainCount == 1 && full.audioSourceCount == 2 &&
              full.animationCount == 2 && full.scriptCount == 1,
          "v2 full component counts");
    CHECK(full.audio.clipCount() == 2 && full.animations.clipCount() == 2,
          "v2 full clip libraries");
    CHECK(full.terrains.size() == 1, "v2 terrain heightmap stored");
    const MeshRenderer* orb =
        full.scene.registry().get<MeshRenderer>(full.idMap[4]);
    CHECK(orb && nearVec(orb->emissive, {1.0f, 0.45f, 0.1f}) &&
              near(orb->emissiveIntensity, 2.5f),
          "v2 emissive material parsed");
    // Simulate every declared system for 2 s.
    PhysicsWorld world;
    ParticleSystem particles;
    ScriptSystem scripts;
    std::vector<std::string> log;
    ScriptStats scriptStats;
    for (int i = 0; i < 120; ++i) {
        world.step(full.scene, 1.0f / 60.0f);
        full.animations.update(full.scene, 1.0f / 60.0f);
        ScriptHost host;
        host.particles = &particles;
        host.audio = &full.audio;
        host.dt = 1.0f / 60.0f;
        host.time = i / 60.0f;
        host.log = &log;
        scriptStats = scripts.update(full.scene, host);
        particles.update(full.scene, 1.0f / 60.0f);
    }
    CHECK(particles.aliveCount() > 0, "v2 particles simulate");
    CHECK(scriptStats.errors == 0, "v2 script runs without errors");
    std::vector<float> mix = full.audio.mixScene(full.scene, 1.0);
    AudioStats audioStats = measureAudio(mix, 2);
    CHECK(audioStats.peak > 0.01, "v2 audio sources mix audibly");
    RenderSettings post;
    post.bloom = true;
    post.particles = &particles;
    SoftwareRenderer renderer;
    RenderStats stats;
    Image img = renderer.render(full.scene, full.camera, 320, 240, &stats, post);
    CHECK(stats.postApplied && stats.hdrTarget, "v2 sample renders with post");
    CHECK(stats.particlesDrawn > 0, "v2 particles drawn");
    (void)img;
    // Strict validation: v1 rejects v2 components and emissive.
    auto v1particles = loadSceneJson(
        R"({"format":"triforge-scene","version":1,"entities":[{"id":1,"name":"A","components":{"particles":{"rate":10}}}]})");
    CHECK(!v1particles.ok, "v1 particles rejected");
    auto v1emissive = loadSceneJson(
        R"({"format":"triforge-scene","version":1,"entities":[{"id":1,"name":"A","components":{"mesh":{"kind":"cube"},"material":{"emissive":[1,0,0]}}}]})");
    CHECK(!v1emissive.ok, "v1 emissive rejected");
    auto badRate = loadSceneJson(
        R"({"format":"triforge-scene","version":2,"entities":[{"id":1,"name":"A","components":{"particles":{"rate":-5}}}]})");
    CHECK(!badRate.ok, "v2 negative particle rate rejected");
    auto typoField = loadSceneJson(
        R"({"format":"triforge-scene","version":2,"entities":[{"id":1,"name":"A","components":{"particles":{"spreadDegrees":20}}}]})");
    CHECK(!typoField.ok, "v2 unknown particles field rejected");
    auto badTerrain = loadSceneJson(
        R"({"format":"triforge-scene","version":2,"entities":[{"id":1,"name":"A","components":{"terrain":{"resolution":1}}}]})");
    CHECK(!badTerrain.ok, "v2 terrain resolution 1 rejected");
    auto absHeightmap = loadSceneJson(
        R"({"format":"triforge-scene","version":2,"entities":[{"id":1,"name":"A","components":{"terrain":{"heightmap":"/etc/h.ppm"}}}]})");
    CHECK(!absHeightmap.ok, "v2 absolute heightmap rejected");
    auto badAudio = loadSceneJson(
        R"({"format":"triforge-scene","version":2,"entities":[{"id":1,"name":"A","components":{"audio":{"kind":"tone","frequency":0}}}]})");
    CHECK(!badAudio.ok, "v2 tone frequency 0 rejected");
    auto badDist = loadSceneJson(
        R"({"format":"triforge-scene","version":2,"entities":[{"id":1,"name":"A","components":{"audio":{"kind":"noise","min_distance":10,"max_distance":5}}}]})");
    CHECK(!badDist.ok, "v2 audio min>=max distance rejected");
    auto badClip = loadSceneJson(
        R"({"format":"triforge-scene","version":2,"entities":[{"id":1,"name":"A","components":{"animation":{"clip":"walk"}}}]})");
    CHECK(!badClip.ok, "v2 unknown animation clip rejected");
    auto scriptBoth = loadSceneJson(
        R"({"format":"triforge-scene","version":2,"entities":[{"id":1,"name":"A","components":{"script":{"source":"let x = 1;","path":"a.tfs"}}}]})");
    CHECK(!scriptBoth.ok, "v2 script source+path rejected");
    auto badEmissive = loadSceneJson(
        R"({"format":"triforge-scene","version":2,"entities":[{"id":1,"name":"A","components":{"mesh":{"kind":"cube"},"material":{"emissive":[-1,0,0]}}}]})");
    CHECK(!badEmissive.ok, "v2 negative emissive rejected");
    auto meshTerrain = loadSceneJson(
        R"({"format":"triforge-scene","version":2,"entities":[{"id":1,"name":"A","components":{"mesh":{"kind":"cube"},"terrain":{"seed":1}}}]})");
    CHECK(!meshTerrain.ok, "v2 mesh+terrain conflict rejected");
}

// Post-processing + emissive (v0.9): bloom halo, grading, vignette, FXAA
// in software; GL HDR target + bloom when a display exists.
static void testPostProcessing() {
    Scene scene;
    int sphere = scene.addMesh(makeSphere(0.55f, 40, 28));
    int plane = scene.addMesh(makePlane(16.0f));
    Entity ground = scene.createEntity({0, -0.85f, -1.0f});
    scene.registry().add<MeshRenderer>(ground, {plane, {0.16f, 0.18f, 0.24f}, 0.9f, 0.0f});
    Entity orb = scene.createEntity({0, 0.2f, 0});
    MeshRenderer orbMr{sphere, {0.05f, 0.05f, 0.05f}, 0.35f, 0.0f};
    orbMr.emissive = {1.0f, 0.42f, 0.08f};
    orbMr.emissiveIntensity = 3.2f;
    scene.registry().add<MeshRenderer>(orb, orbMr);
    Entity sun = scene.createEntity();
    scene.registry().add<DirectionalLight>(sun, {{-0.5f, -1.0f, -0.35f}, {0.8f, 0.85f, 1.0f}, 0.55f});
    Entity cam = scene.createEntity({0, 1.2f, 6.5f});
    scene.registry().add<Camera>(cam, {55.0f, 0.1f, 100.0f, {0, 0, 0}});

    SoftwareRenderer renderer;
    RenderStats plainStats, bloomStats;
    Image plain = renderer.render(scene, cam, 320, 240, &plainStats);
    RenderSettings bloom;
    bloom.bloom = true;
    bloom.fxaa = true;
    Image bloomed = renderer.render(scene, cam, 320, 240, &bloomStats, bloom);
    CHECK(!plainStats.postApplied && !plainStats.hdrTarget,
          "post off by default");
    CHECK(bloomStats.postApplied && bloomStats.hdrTarget,
          "software post uses linear HDR buffer");
    std::size_t changed = 0;
    double haloGain = 0.0;
    for (std::size_t i = 0; i < plain.pixels.size(); ++i) {
        Vec3 d = bloomed.pixels[i] - plain.pixels[i];
        if (std::fabs(d.x) + std::fabs(d.y) + std::fabs(d.z) > 0.03f) ++changed;
        haloGain += std::max(0.0f, d.x);
    }
    std::printf("post software: bloom changed %zu px, red halo gain %.1f\n",
                changed, haloGain);
    CHECK(changed > 200, "bloom changes many pixels");
    CHECK(haloGain > 5.0, "bloom adds emissive halo light");
    // Emissive alone (no bloom) makes the orb bright.
    Vec3 center = plain.at(160, 120);
    CHECK(center.x > 0.7f && center.x > center.z + 0.3f,
          "emissive orb renders bright orange");
    // Vignette darkens corners, saturation 0 grayscales.
    RenderSettings vig;
    vig.vignette = 0.8f;
    Image vignetted = renderer.render(scene, cam, 320, 240, nullptr, vig);
    CHECK(vignetted.at(2, 2).length() < plain.at(2, 2).length() * 0.75f,
          "vignette darkens corners");
    RenderSettings gray;
    gray.saturation = 0.0f;
    Image grayscaled = renderer.render(scene, cam, 320, 240, nullptr, gray);
    Vec3 g = grayscaled.at(160, 120);
    CHECK(std::fabs(g.x - g.y) < 0.02f && std::fabs(g.y - g.z) < 0.02f,
          "saturation 0 is grayscale");
    RenderSettings contrast;
    contrast.contrast = 1.6f;
    Image contrasted = renderer.render(scene, cam, 320, 240, nullptr, contrast);
    std::size_t contrastChanged = 0;
    for (std::size_t i = 0; i < plain.pixels.size(); ++i) {
        Vec3 d = contrasted.pixels[i] - plain.pixels[i];
        if (std::fabs(d.x) + std::fabs(d.y) + std::fabs(d.z) > 0.03f)
            ++contrastChanged;
    }
    CHECK(contrastChanged > 200, "contrast grading changes frame");
#if defined(ENGINE_HAS_X11)
    const char* disp = std::getenv("DISPLAY");
    if (disp && disp[0]) {
        std::string error;
        auto window = createWindow(WindowBackend::X11, {"PostTest", 320, 240, true}, &error);
        CHECK(window != nullptr, "post gl window");
        if (window) {
            std::vector<Event> drain; window->pollEvents(drain);
            GlRenderer gl;
            auto glPlain = gl.render(*window, scene, cam, 320, 240);
            RenderSettings glPost;
            glPost.bloom = true;
            glPost.fxaa = true;
            glPost.vignette = 0.35f;
            auto glBloomed = gl.render(*window, scene, cam, 320, 240, glPost);
            CHECK(glPlain.ok && glBloomed.ok, "gl post renders");
            CHECK(!glPlain.stats.postApplied, "gl post off by default");
            CHECK(glBloomed.stats.postApplied, "gl post applied");
            std::printf("post gl: hdr target %s\n",
                        glBloomed.stats.hdrTarget ? "RGBA16F" : "RGBA8 fallback");
            std::size_t glChanged = 0;
            double glHalo = 0.0;
            for (std::size_t i = 0; i < glPlain.image.pixels.size(); ++i) {
                Vec3 d = glBloomed.image.pixels[i] - glPlain.image.pixels[i];
                if (std::fabs(d.x) + std::fabs(d.y) + std::fabs(d.z) > 0.03f)
                    ++glChanged;
                glHalo += std::max(0.0f, d.x);
            }
            std::printf("post gl: bloom changed %zu px, red halo gain %.1f\n",
                        glChanged, glHalo);
            CHECK(glChanged > 200, "gl bloom changes many pixels");
            CHECK(glHalo > 5.0, "gl bloom adds emissive halo");
            // renderToTexture post path (editor viewport).
            auto tex = gl.renderToTexture(*window, scene, cam, 320, 240, glPost);
            CHECK(tex.ok && tex.stats.postApplied, "gl renderToTexture post");
            window->requestClose();
        }
    }
#endif
}


int main() {
    testMath();
    testECS();
    testHierarchy();
    testRenderer();
    testRHI();
    testSceneLoader();
    testPlatform();
    testInput();
    testFrameLoop();
    testCameraControllers();
    testVulkanProbe();
    testGltf();
    testTexturesAndSky();
    testX11AndGl();
    testPbrAndShadows();
    testHostAndPlay();
    testTextInput();
    testShadowAcne();
    testPhysics();
    testParticles();
    testAudio();
    testAnimation();
    testTerrain();
    testScripting();
    testGameAndHud();
    testCullingLodInstancing();
    testContractV2Full();
    testPostProcessing();
    std::printf("tests: %d passed, %d failed\n", g_passed, g_failed);
    return g_failed == 0 ? 0 : 1;
}
