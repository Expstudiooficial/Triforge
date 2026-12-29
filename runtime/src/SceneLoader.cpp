#include "engine/SceneLoader.h"
#include "engine/GltfLoader.h"
#include "engine/Json.h"
#include "engine/Particles.h"
#include "engine/Physics.h"
#include "engine/Script.h"
#include <algorithm>
#include <cmath>
#include <initializer_list>
#include <cstdio>
#include <set>

namespace engine {

Quaternion eulerXYZDegrees(Vec3 d) {
    Quaternion qx = Quaternion::axisAngle({1, 0, 0}, radians(d.x));
    Quaternion qy = Quaternion::axisAngle({0, 1, 0}, radians(d.y));
    Quaternion qz = Quaternion::axisAngle({0, 0, 1}, radians(d.z));
    return (qx * qy * qz).normalized();
}

namespace {

bool readVec3(const Json* j, Vec3& out) {
    if (!j || !j->isArray() || j->array.size() != 3) return false;
    for (int i = 0; i < 3; ++i)
        if (!j->array[static_cast<std::size_t>(i)].isNumber()) return false;
    out = {static_cast<float>(j->array[0].number),
           static_cast<float>(j->array[1].number),
           static_cast<float>(j->array[2].number)};
    return std::isfinite(out.x) && std::isfinite(out.y) && std::isfinite(out.z);
}
float numOr(const Json* obj, const char* key, float fallback) {
    const Json* v = obj ? obj->find(key) : nullptr;
    return (v && v->isNumber()) ? static_cast<float>(v->number) : fallback;
}
bool isAbsolutePath(const std::string& p) {
    if (!p.empty() && (p[0] == '/' || p[0] == '\\')) return true;
    return p.size() > 2 && std::isalpha(static_cast<unsigned char>(p[0])) && p[1] == ':';
}

// Contract v2 "physics" component. Strict on purpose: unknown fields,
// wrong types and out-of-range values are errors, never silent clamps,
// so editor authoring mistakes surface at load time. Defaults match
// RigidBody/Collider member defaults. Returns "" on success.
std::string parsePhysics(const Json& comp, RigidBody& body, Collider& collider) {
    if (!comp.isObject()) return "physics must be an object";
    static const char* kFields[] = {"body",    "mass",        "restitution",
                                    "friction", "gravity_scale", "use_gravity",
                                    "collider"};
    for (const auto& [key, _] : comp.object) {
        bool known = false;
        for (const char* f : kFields) known = known || key == f;
        if (!known) return "unknown physics field: " + key;
    }
    std::string bodyKind = "dynamic";
    if (const Json* b = comp.find("body")) {
        if (!b->isString()) return "physics.body must be a string";
        bodyKind = b->str;
    }
    if (bodyKind == "static") body.isStatic = true;
    else if (bodyKind == "dynamic") body.isStatic = false;
    else return "physics.body must be \"static\" or \"dynamic\" (got \"" + bodyKind + "\")";

    auto number = [&](const char* key, float fallback, float& out) -> std::string {
        const Json* v = comp.find(key);
        if (!v) { out = fallback; return ""; }
        if (!v->isNumber() || !std::isfinite(v->number))
            return std::string("physics.") + key + " must be a finite number";
        out = static_cast<float>(v->number);
        return "";
    };
    std::string err;
    if (!(err = number("mass", 1.0f, body.mass)).empty()) return err;
    if (!(err = number("restitution", 0.2f, body.restitution)).empty()) return err;
    if (!(err = number("friction", 0.5f, body.friction)).empty()) return err;
    if (!(err = number("gravity_scale", 1.0f, body.gravityScale)).empty()) return err;
    if (!body.isStatic && body.mass <= 0.0f)
        return "physics.mass must be > 0 for a dynamic body";
    if (body.restitution < 0.0f || body.restitution > 1.0f)
        return "physics.restitution must be in [0,1]";
    if (body.friction < 0.0f) return "physics.friction must be >= 0";
    if (const Json* ug = comp.find("use_gravity")) {
        if (!ug->isBool()) return "physics.use_gravity must be a boolean";
        body.useGravity = ug->boolean;
    }

    const Json* col = comp.find("collider");
    if (!col) return ""; // defaults: box, half_extents 0.5, offset 0, not trigger
    if (!col->isObject()) return "physics.collider must be an object";
    static const char* kColFields[] = {"kind", "half_extents", "radius",
                                       "half_height", "offset", "is_trigger"};
    for (const auto& [key, _] : col->object) {
        bool known = false;
        for (const char* f : kColFields) known = known || key == f;
        if (!known) return "unknown physics.collider field: " + key;
    }
    std::string kind = "box";
    if (const Json* k = col->find("kind")) {
        if (!k->isString()) return "physics.collider.kind must be a string";
        kind = k->str;
    }
    if (kind == "box") collider.shape = ColliderShape::Box;
    else if (kind == "sphere") collider.shape = ColliderShape::Sphere;
    else if (kind == "capsule") collider.shape = ColliderShape::Capsule;
    else return "physics.collider.kind must be box|sphere|capsule (got \"" + kind + "\")";

    if (const Json* he = col->find("half_extents")) {
        if (!readVec3(he, collider.halfExtents))
            return "physics.collider.half_extents must be [x,y,z] finite numbers";
        if (collider.halfExtents.x <= 0 || collider.halfExtents.y <= 0 ||
            collider.halfExtents.z <= 0)
            return "physics.collider.half_extents components must be > 0";
    }
    auto colNumber = [&](const char* key, float& out) -> std::string {
        const Json* v = col->find(key);
        if (!v) return "";
        if (!v->isNumber() || !std::isfinite(v->number))
            return std::string("physics.collider.") + key + " must be a finite number";
        out = static_cast<float>(v->number);
        return "";
    };
    if (!(err = colNumber("radius", collider.radius)).empty()) return err;
    if (collider.radius <= 0.0f) return "physics.collider.radius must be > 0";
    if (!(err = colNumber("half_height", collider.halfHeight)).empty()) return err;
    if (collider.halfHeight < 0.0f)
        return "physics.collider.half_height must be >= 0";
    if (const Json* off = col->find("offset")) {
        if (!readVec3(off, collider.offset))
            return "physics.collider.offset must be [x,y,z] finite numbers";
    }
    if (const Json* trig = col->find("is_trigger")) {
        if (!trig->isBool()) return "physics.collider.is_trigger must be a boolean";
        collider.isTrigger = trig->boolean;
    }
    return "";
}

// ---- Contract v2 components (particles/terrain/audio/animation/script) --
// Same strictness as physics: unknown fields, wrong types, fields that do
// not apply to the chosen kind, and out-of-range values are load errors,
// never silent clamps. Defaults match the runtime component defaults.
// Each parser returns "" on success or an error message (without the
// entity prefix; the caller adds it).

bool isV2Component(const std::string& type) {
    return type == "physics" || type == "particles" || type == "terrain" ||
           type == "audio" || type == "animation" || type == "script";
}

std::string unknownField(const Json& comp, const char* prefix,
                         std::initializer_list<const char*> fields) {
    for (const auto& [key, _] : comp.object) {
        bool known = false;
        for (const char* f : fields) known = known || key == f;
        if (!known) return std::string("unknown ") + prefix + " field: " + key;
    }
    return "";
}
std::string fieldNumber(const Json& comp, const char* prefix, const char* key,
                        float fallback, float& out) {
    const Json* v = comp.find(key);
    if (!v) { out = fallback; return ""; }
    if (!v->isNumber() || !std::isfinite(v->number))
        return std::string(prefix) + "." + key + " must be a finite number";
    out = static_cast<float>(v->number);
    return "";
}
std::string fieldBool(const Json& comp, const char* prefix, const char* key,
                      bool fallback, bool& out) {
    const Json* v = comp.find(key);
    if (!v) { out = fallback; return ""; }
    if (!v->isBool())
        return std::string(prefix) + "." + key + " must be a boolean";
    out = v->boolean;
    return "";
}
std::string fieldString(const Json& comp, const char* prefix, const char* key,
                        const std::string& fallback, std::string& out) {
    const Json* v = comp.find(key);
    if (!v) { out = fallback; return ""; }
    if (!v->isString())
        return std::string(prefix) + "." + key + " must be a string";
    out = v->str;
    return "";
}
std::string fieldVec3(const Json& comp, const char* prefix, const char* key,
                      Vec3 fallback, Vec3& out) {
    const Json* v = comp.find(key);
    if (!v) { out = fallback; return ""; }
    if (!readVec3(v, out))
        return std::string(prefix) + "." + key + " must be [x,y,z] finite numbers";
    return "";
}
std::string fieldInteger(const Json& comp, const char* prefix, const char* key,
                         long long fallback, long long& out) {
    const Json* v = comp.find(key);
    if (!v) { out = fallback; return ""; }
    if (!v->isNumber() || !std::isfinite(v->number) ||
        std::floor(v->number) != v->number || v->number < -9.0e18 ||
        v->number > 9.0e18)
        return std::string(prefix) + "." + key + " must be an integer";
    out = static_cast<long long>(v->number);
    return "";
}
bool nonNegativeColor(Vec3 c) { return c.x >= 0 && c.y >= 0 && c.z >= 0; }
std::string joinPath(const std::string& base, const std::string& path) {
    return base.empty() ? path : base + "/" + path;
}
bool readTextFile(const std::string& path, std::string& out) {
    std::FILE* f = std::fopen(path.c_str(), "rb");
    if (!f) return false;
    char buf[8192];
    std::size_t n;
    out.clear();
    while ((n = std::fread(buf, 1, sizeof(buf), f)) > 0) out.append(buf, n);
    std::fclose(f);
    return true;
}

std::string parseParticles(const Json& comp, ParticleEmitter& e) {
    if (!comp.isObject()) return "particles must be an object";
    std::string err = unknownField(comp, "particles",
        {"rate", "lifetime", "lifetime_jitter", "speed", "speed_jitter",
         "direction", "spread_deg", "gravity_factor", "drag", "color_start",
         "color_end", "alpha_start", "alpha_end", "size_start", "size_end",
         "max_particles", "emitting"});
    if (!err.empty()) return err;
    if (!(err = fieldNumber(comp, "particles", "rate", e.rate, e.rate)).empty()) return err;
    if (!(err = fieldNumber(comp, "particles", "lifetime", e.lifetime, e.lifetime)).empty()) return err;
    if (!(err = fieldNumber(comp, "particles", "lifetime_jitter", e.lifetimeJitter, e.lifetimeJitter)).empty()) return err;
    if (!(err = fieldNumber(comp, "particles", "speed", e.speed, e.speed)).empty()) return err;
    if (!(err = fieldNumber(comp, "particles", "speed_jitter", e.speedJitter, e.speedJitter)).empty()) return err;
    if (!(err = fieldVec3(comp, "particles", "direction", e.direction, e.direction)).empty()) return err;
    if (!(err = fieldNumber(comp, "particles", "spread_deg", e.spreadDegrees, e.spreadDegrees)).empty()) return err;
    if (!(err = fieldNumber(comp, "particles", "gravity_factor", e.gravityFactor, e.gravityFactor)).empty()) return err;
    if (!(err = fieldNumber(comp, "particles", "drag", e.drag, e.drag)).empty()) return err;
    if (!(err = fieldVec3(comp, "particles", "color_start", e.startColor, e.startColor)).empty()) return err;
    if (!(err = fieldVec3(comp, "particles", "color_end", e.endColor, e.endColor)).empty()) return err;
    if (!(err = fieldNumber(comp, "particles", "alpha_start", e.startAlpha, e.startAlpha)).empty()) return err;
    if (!(err = fieldNumber(comp, "particles", "alpha_end", e.endAlpha, e.endAlpha)).empty()) return err;
    if (!(err = fieldNumber(comp, "particles", "size_start", e.startSize, e.startSize)).empty()) return err;
    if (!(err = fieldNumber(comp, "particles", "size_end", e.endSize, e.endSize)).empty()) return err;
    long long maxParticles = static_cast<long long>(e.maxParticles);
    if (!(err = fieldInteger(comp, "particles", "max_particles", maxParticles, maxParticles)).empty()) return err;
    if (!(err = fieldBool(comp, "particles", "emitting", e.emitting, e.emitting)).empty()) return err;

    if (e.rate < 0) return "particles.rate must be >= 0";
    if (e.lifetime <= 0) return "particles.lifetime must be > 0";
    if (e.lifetimeJitter < 0 || e.lifetimeJitter > 1)
        return "particles.lifetime_jitter must be in [0,1]";
    if (e.speed < 0) return "particles.speed must be >= 0";
    if (e.speedJitter < 0 || e.speedJitter > 1)
        return "particles.speed_jitter must be in [0,1]";
    if (e.direction.length() <= 0)
        return "particles.direction must be a non-zero vector";
    if (e.spreadDegrees < 0 || e.spreadDegrees > 180)
        return "particles.spread_deg must be in [0,180]";
    if (e.drag < 0) return "particles.drag must be >= 0";
    if (!nonNegativeColor(e.startColor))
        return "particles.color_start components must be >= 0";
    if (!nonNegativeColor(e.endColor))
        return "particles.color_end components must be >= 0";
    if (e.startAlpha < 0 || e.startAlpha > 1)
        return "particles.alpha_start must be in [0,1]";
    if (e.endAlpha < 0 || e.endAlpha > 1)
        return "particles.alpha_end must be in [0,1]";
    if (e.startSize < 0) return "particles.size_start must be >= 0";
    if (e.endSize < 0) return "particles.size_end must be >= 0";
    if (maxParticles < 1 || maxParticles > 1000000)
        return "particles.max_particles must be an integer in [1,1000000]";
    e.maxParticles = static_cast<std::size_t>(maxParticles);
    return "";
}

// Terrain: procedural (seed/resolution) XOR heightmap image file.
// Fills `out`; the caller builds the mesh and stores the heightmap.
std::string parseTerrain(const Json& comp, const std::string& baseDirectory,
                         Heightmap& out) {
    if (!comp.isObject()) return "terrain must be an object";
    std::string err = unknownField(comp, "terrain",
        {"seed", "size", "resolution", "height_scale", "heightmap"});
    if (!err.empty()) return err;
    float size = 40.0f, heightScale = 4.0f;
    if (!(err = fieldNumber(comp, "terrain", "size", size, size)).empty()) return err;
    if (!(err = fieldNumber(comp, "terrain", "height_scale", heightScale, heightScale)).empty()) return err;
    if (size <= 0) return "terrain.size must be > 0";
    if (heightScale < 0) return "terrain.height_scale must be >= 0";

    if (const Json* hm = comp.find("heightmap")) {
        if (comp.find("seed") || comp.find("resolution"))
            return "terrain.seed/resolution do not apply with terrain.heightmap";
        if (!hm->isString() || hm->str.empty())
            return "terrain.heightmap must be a non-empty relative path string";
        if (isAbsolutePath(hm->str))
            return "absolute terrain heightmap path rejected: " + hm->str;
        std::string loadError;
        if (!loadHeightmapFile(joinPath(baseDirectory, hm->str), size,
                               heightScale, out, loadError))
            return "terrain heightmap load failed (" + hm->str + "): " + loadError;
    } else {
        long long seed = 1, resolution = 97;
        if (!(err = fieldInteger(comp, "terrain", "seed", seed, seed)).empty()) return err;
        if (!(err = fieldInteger(comp, "terrain", "resolution", resolution, resolution)).empty()) return err;
        if (seed < 0 || seed > 4294967295LL)
            return "terrain.seed must be an integer in [0,4294967295]";
        if (resolution < 2 || resolution > 513)
            return "terrain.resolution must be an integer in [2,513]";
        out = makeProceduralHeightmap(static_cast<int>(resolution), size,
                                      heightScale,
                                      static_cast<std::uint32_t>(seed));
    }
    if (!out.valid() || out.width < 2 || out.depth < 2)
        return "terrain heightmap is not a usable grid (need at least 2x2)";
    return "";
}

std::string parseAudio(const Json& comp, const std::string& baseDirectory,
                       AudioEngine& audio, AudioSource& src) {
    if (!comp.isObject()) return "audio must be an object";
    std::string err = unknownField(comp, "audio",
        {"kind", "frequency", "duration", "waveform", "seed", "lowpass",
         "path", "volume", "pan", "pitch", "loop", "positional",
         "min_distance", "max_distance", "playing", "autoplay"});
    if (!err.empty()) return err;
    std::string kind = "tone";
    if (!(err = fieldString(comp, "audio", "kind", kind, kind)).empty()) return err;
    if (kind != "tone" && kind != "noise" && kind != "wav")
        return "audio.kind must be tone|noise|wav (got \"" + kind + "\")";
    // Fields that do not apply to the chosen kind are authoring errors.
    auto inapplicable = [&](const char* key) -> std::string {
        return comp.find(key) ? std::string("audio.") + key +
                                    " does not apply to kind \"" + kind + "\""
                              : "";
    };
    if (kind != "tone") {
        if (!(err = inapplicable("frequency")).empty()) return err;
        if (!(err = inapplicable("waveform")).empty()) return err;
    }
    if (kind != "noise") {
        if (!(err = inapplicable("seed")).empty()) return err;
        if (!(err = inapplicable("lowpass")).empty()) return err;
    }
    if (kind != "wav") {
        if (!(err = inapplicable("path")).empty()) return err;
    } else if (!(err = inapplicable("duration")).empty()) return err;

    if (!(err = fieldNumber(comp, "audio", "volume", src.volume, src.volume)).empty()) return err;
    if (!(err = fieldNumber(comp, "audio", "pan", src.pan, src.pan)).empty()) return err;
    if (!(err = fieldNumber(comp, "audio", "pitch", src.pitch, src.pitch)).empty()) return err;
    if (!(err = fieldBool(comp, "audio", "loop", src.loop, src.loop)).empty()) return err;
    if (!(err = fieldBool(comp, "audio", "positional", src.positional, src.positional)).empty()) return err;
    if (!(err = fieldNumber(comp, "audio", "min_distance", src.minDistance, src.minDistance)).empty()) return err;
    if (!(err = fieldNumber(comp, "audio", "max_distance", src.maxDistance, src.maxDistance)).empty()) return err;
    bool playing = false, autoplay = false;
    if (!(err = fieldBool(comp, "audio", "playing", false, playing)).empty()) return err;
    if (!(err = fieldBool(comp, "audio", "autoplay", false, autoplay)).empty()) return err;
    if (comp.find("playing") && comp.find("autoplay") && playing != autoplay)
        return "audio.playing and audio.autoplay disagree";
    src.playing = playing || autoplay;
    if (src.volume < 0 || src.volume > 8) return "audio.volume must be in [0,8]";
    if (src.pan < -1 || src.pan > 1) return "audio.pan must be in [-1,1]";
    if (src.pitch <= 0) return "audio.pitch must be > 0";
    if (src.minDistance < 0) return "audio.min_distance must be >= 0";
    if (src.maxDistance <= src.minDistance)
        return "audio.max_distance must be > audio.min_distance";

    AudioClip clip;
    if (kind == "tone") {
        float frequency = 440.0f, duration = 1.0f;
        std::string waveform = "sine";
        if (!(err = fieldNumber(comp, "audio", "frequency", frequency, frequency)).empty()) return err;
        if (!(err = fieldNumber(comp, "audio", "duration", duration, duration)).empty()) return err;
        if (!(err = fieldString(comp, "audio", "waveform", waveform, waveform)).empty()) return err;
        if (frequency <= 0) return "audio.frequency must be > 0";
        if (duration <= 0 || duration > 600)
            return "audio.duration must be in (0,600] seconds";
        Waveform wave;
        if (waveform == "sine") wave = Waveform::Sine;
        else if (waveform == "square") wave = Waveform::Square;
        else if (waveform == "sawtooth") wave = Waveform::Sawtooth;
        else if (waveform == "triangle") wave = Waveform::Triangle;
        else return "audio.waveform must be sine|square|sawtooth|triangle (got \"" +
                    waveform + "\")";
        clip = makeTone(frequency, duration, audio.sampleRate(), wave);
        clip.name = "tone";
    } else if (kind == "noise") {
        float duration = 1.0f, lowpass = 1.0f;
        long long seed = 1;
        if (!(err = fieldNumber(comp, "audio", "duration", duration, duration)).empty()) return err;
        if (!(err = fieldNumber(comp, "audio", "lowpass", lowpass, lowpass)).empty()) return err;
        if (!(err = fieldInteger(comp, "audio", "seed", seed, seed)).empty()) return err;
        if (duration <= 0 || duration > 600)
            return "audio.duration must be in (0,600] seconds";
        if (lowpass <= 0 || lowpass > 1) return "audio.lowpass must be in (0,1]";
        if (seed < 0) return "audio.seed must be >= 0";
        clip = makeNoise(duration, audio.sampleRate(),
                         static_cast<std::uint64_t>(seed), 0.5f, lowpass);
        clip.name = "noise";
    } else { // wav
        std::string path;
        if (!(err = fieldString(comp, "audio", "path", "", path)).empty()) return err;
        if (path.empty()) return "audio.path is required for kind \"wav\"";
        if (isAbsolutePath(path)) return "absolute audio path rejected: " + path;
        std::string loadError;
        if (!loadWavFile(joinPath(baseDirectory, path), clip, loadError))
            return "audio wav load failed (" + path + "): " + loadError;
    }
    src.clipId = audio.addClip(std::move(clip));
    if (src.clipId < 0) return "audio clip is invalid/empty";
    return "";
}

std::string parseAnimation(const Json& comp, AnimationSystem& animations,
                           AnimationPlayer& player) {
    if (!comp.isObject()) return "animation must be an object";
    std::string err = unknownField(comp, "animation",
        {"clip", "duration", "loop_mode", "speed", "playing", "height",
         "radius", "revolutions", "axis"});
    if (!err.empty()) return err;
    std::string clip;
    if (!(err = fieldString(comp, "animation", "clip", "", clip)).empty()) return err;
    if (clip.empty()) return "animation.clip is required (bounce|spin|orbit)";
    if (clip != "bounce" && clip != "spin" && clip != "orbit")
        return "animation.clip must be bounce|spin|orbit (got \"" + clip + "\")";
    auto inapplicable = [&](const char* key) -> std::string {
        return comp.find(key) ? std::string("animation.") + key +
                                    " does not apply to clip \"" + clip + "\""
                              : "";
    };
    if (clip == "spin") {
        if (!(err = inapplicable("height")).empty()) return err;
        if (!(err = inapplicable("radius")).empty()) return err;
    }
    if (clip != "orbit" && !(err = inapplicable("radius")).empty()) return err;
    if (clip != "spin") {
        if (!(err = inapplicable("revolutions")).empty()) return err;
        if (!(err = inapplicable("axis")).empty()) return err;
    }

    float duration = clip == "bounce" ? 1.0f : clip == "spin" ? 2.0f : 4.0f;
    float height = clip == "bounce" ? 1.0f : 0.0f;
    float radius = 2.0f, revolutions = 1.0f;
    Vec3 axis{0, 1, 0};
    std::string loopMode = "loop";
    if (!(err = fieldNumber(comp, "animation", "duration", duration, duration)).empty()) return err;
    if (!(err = fieldNumber(comp, "animation", "height", height, height)).empty()) return err;
    if (!(err = fieldNumber(comp, "animation", "radius", radius, radius)).empty()) return err;
    if (!(err = fieldNumber(comp, "animation", "revolutions", revolutions, revolutions)).empty()) return err;
    if (!(err = fieldVec3(comp, "animation", "axis", axis, axis)).empty()) return err;
    if (!(err = fieldString(comp, "animation", "loop_mode", loopMode, loopMode)).empty()) return err;
    if (!(err = fieldNumber(comp, "animation", "speed", player.speed, player.speed)).empty()) return err;
    if (!(err = fieldBool(comp, "animation", "playing", player.playing, player.playing)).empty()) return err;
    if (duration <= 0) return "animation.duration must be > 0";
    if (clip == "bounce" && height < 0) return "animation.height must be >= 0";
    if (clip == "orbit" && radius <= 0) return "animation.radius must be > 0";
    if (clip == "spin" && revolutions == 0)
        return "animation.revolutions must be non-zero";
    if (clip == "spin" && axis.length() <= 0)
        return "animation.axis must be a non-zero vector";
    if (player.speed == 0) return "animation.speed must be non-zero";
    if (loopMode == "loop") player.loopMode = LoopMode::Loop;
    else if (loopMode == "once") player.loopMode = LoopMode::Once;
    else if (loopMode == "ping_pong") player.loopMode = LoopMode::PingPong;
    else return "animation.loop_mode must be loop|once|ping_pong (got \"" +
                loopMode + "\")";

    AnimationClip made = clip == "bounce" ? makeBounceClip(height, duration)
                         : clip == "spin" ? makeSpinClip(duration, revolutions, axis)
                                          : makeOrbitClip(radius, height, duration);
    player.clipId = animations.addClip(std::move(made));
    return "";
}

std::string parseScript(const Json& comp, const std::string& baseDirectory,
                        ScriptComponent& script) {
    if (!comp.isObject()) return "script must be an object";
    std::string err = unknownField(comp, "script",
        {"source", "path", "name", "instruction_budget"});
    if (!err.empty()) return err;
    const bool hasSource = comp.find("source") != nullptr;
    const bool hasPath = comp.find("path") != nullptr;
    if (hasSource == hasPath)
        return "script needs exactly one of script.source / script.path";
    if (hasSource) {
        if (!(err = fieldString(comp, "script", "source", "", script.source)).empty())
            return err;
        if (script.source.empty()) return "script.source must be non-empty";
    } else {
        std::string path;
        if (!(err = fieldString(comp, "script", "path", "", path)).empty()) return err;
        if (path.empty()) return "script.path must be a non-empty relative path";
        if (isAbsolutePath(path)) return "absolute script path rejected: " + path;
        if (!readTextFile(joinPath(baseDirectory, path), script.source))
            return "script file load failed: " + path;
        if (script.source.empty()) return "script file is empty: " + path;
    }
    if (!(err = fieldString(comp, "script", "name", "", script.name)).empty())
        return err;
    long long budget = script.instructionBudget;
    if (!(err = fieldInteger(comp, "script", "instruction_budget", budget, budget)).empty())
        return err;
    if (budget < 1 || budget > 10000000)
        return "script.instruction_budget must be an integer in [1,10000000]";
    script.instructionBudget = static_cast<int>(budget);
    return "";
}

// Material in v2: strict like the other v2 components (unknown fields and
// out-of-range values are errors, no clamping), including the new emissive
// fields. v1 materials keep the old lenient behavior in the caller, except
// that emissive fields there are an error (they are v2-only).
std::string parseMaterialV2(const Json& comp, MeshRenderer& renderer) {
    if (!comp.isObject()) return "material must be an object";
    std::string err = unknownField(comp, "material",
        {"albedo", "roughness", "metallic", "emissive", "emissive_intensity"});
    if (!err.empty()) return err;
    if (!(err = fieldVec3(comp, "material", "albedo", renderer.baseColor,
                          renderer.baseColor)).empty()) return err;
    if (!(err = fieldNumber(comp, "material", "roughness", renderer.roughness,
                            renderer.roughness)).empty()) return err;
    if (!(err = fieldNumber(comp, "material", "metallic", renderer.metallic,
                            renderer.metallic)).empty()) return err;
    if (!(err = fieldVec3(comp, "material", "emissive", renderer.emissive,
                          renderer.emissive)).empty()) return err;
    if (!(err = fieldNumber(comp, "material", "emissive_intensity",
                            renderer.emissiveIntensity,
                            renderer.emissiveIntensity)).empty()) return err;
    if (!nonNegativeColor(renderer.baseColor) || renderer.baseColor.x > 1 ||
        renderer.baseColor.y > 1 || renderer.baseColor.z > 1)
        return "material.albedo components must be in [0,1]";
    if (renderer.roughness < 0 || renderer.roughness > 1)
        return "material.roughness must be in [0,1]";
    if (renderer.metallic < 0 || renderer.metallic > 1)
        return "material.metallic must be in [0,1]";
    if (!nonNegativeColor(renderer.emissive))
        return "material.emissive components must be >= 0";
    if (renderer.emissiveIntensity < 0)
        return "material.emissive_intensity must be >= 0";
    return "";
}

struct PendingEntity {
    std::uint64_t id = 0;
    std::uint64_t parent = 0;
    const Json* json = nullptr;
    Entity runtime = kInvalidEntity;
};

} // namespace

SceneLoadResult loadSceneJson(const std::string& jsonText,
                              const std::string& baseDirectory) {
    SceneLoadResult result;
    auto parsed = parseJson(jsonText);
    if (!parsed.ok) {
        result.errors.push_back("JSON parse error: " + parsed.error);
        return result;
    }
    const Json& root = parsed.value;
    if (!root.isObject()) {
        result.errors.push_back("root must be an object");
        return result;
    }
    const Json* format = root.find("format");
    if (!format || !format->isString() || format->str != "triforge-scene") {
        result.errors.push_back("wrong or missing format (expected \"triforge-scene\")");
        return result;
    }
    const Json* version = root.find("version");
    if (!version || !version->isNumber() ||
        (version->number != 1 && version->number != 2)) {
        result.errors.push_back("unsupported version (expected 1 or 2)");
        return result;
    }
    const int sceneVersion = static_cast<int>(version->number);
    if (const Json* name = root.find("name"); name && name->isString())
        result.name = name->str;
    for (const auto& [key, _] : root.object) {
        if (key != "format" && key != "version" && key != "name" && key != "entities")
            result.warnings.push_back("unknown top-level field ignored: " + key);
    }
    const Json* entities = root.find("entities");
    if (!entities || !entities->isArray()) {
        result.errors.push_back("missing entities array");
        return result;
    }

    // Pass 1: ids, duplicates, parents, cycles.
    std::vector<PendingEntity> pending;
    std::set<std::uint64_t> ids;
    for (const Json& e : entities->array) {
        if (!e.isObject()) {
            result.errors.push_back("entity entry is not an object");
            return result;
        }
        const Json* id = e.find("id");
        if (!id || !id->isNumber() || id->number <= 0 ||
            std::floor(id->number) != id->number) {
            result.errors.push_back("entity with missing/invalid id");
            return result;
        }
        PendingEntity p;
        p.id = static_cast<std::uint64_t>(id->number);
        if (!ids.insert(p.id).second) {
            result.errors.push_back("duplicate entity id " + std::to_string(p.id));
            return result;
        }
        p.parent = static_cast<std::uint64_t>(std::max(0.0f, numOr(&e, "parent", 0)));
        p.json = &e;
        pending.push_back(p);
    }
    for (const auto& p : pending) {
        if (p.parent != 0 && ids.count(p.parent) == 0) {
            result.errors.push_back("entity " + std::to_string(p.id) +
                                    " parent " + std::to_string(p.parent) + " does not exist");
            return result;
        }
    }
    {
        std::unordered_map<std::uint64_t, std::uint64_t> parentOf;
        for (const auto& p : pending) parentOf[p.id] = p.parent;
        for (const auto& p : pending) {
            std::set<std::uint64_t> seen;
            std::uint64_t cur = p.id;
            while (cur != 0) {
                if (!seen.insert(cur).second) {
                    result.errors.push_back("parent cycle at entity " + std::to_string(p.id));
                    return result;
                }
                cur = parentOf[cur];
            }
        }
    }
    std::sort(pending.begin(), pending.end(),
              [](const PendingEntity& a, const PendingEntity& b) { return a.id < b.id; });

    // Mesh library: built-ins created lazily, shared by kind.
    std::unordered_map<std::string, int> builtinMeshes;
    auto builtin = [&](const std::string& kind) {
        auto it = builtinMeshes.find(kind);
        if (it != builtinMeshes.end()) return it->second;
        int id = -1;
        if (kind == "cube") id = result.scene.addMesh(makeCube(1.0f));
        else if (kind == "plane") id = result.scene.addMesh(makePlane(1.0f));
        else if (kind == "sphere") id = result.scene.addMesh(makeSphere(0.5f));
        builtinMeshes[kind] = id;
        return id;
    };

    // Pass 2: create entities + transforms (parents linked after).
    for (auto& p : pending) {
        const Json& e = *p.json;
        p.runtime = result.scene.createEntity();
        result.idMap[p.id] = p.runtime;

        std::string name;
        if (const Json* n = e.find("name"); n && n->isString() && !n->str.empty())
            name = n->str;
        else {
            name = "Entity_" + std::to_string(p.id);
            result.warnings.push_back("entity " + std::to_string(p.id) +
                                      " missing name, generated " + name);
        }
        result.names[p.runtime] = name;

        Transform t;
        if (const Json* tr = e.find("transform"); tr && tr->isObject()) {
            Vec3 v;
            if (readVec3(tr->find("position"), v)) t.position = v;
            if (readVec3(tr->find("rotation_euler_deg"), v)) t.rotation = eulerXYZDegrees(v);
            if (readVec3(tr->find("scale"), v)) t.scale = v;
        }
        result.scene.registry().add<Transform>(p.runtime, t);
    }
    for (const auto& p : pending) {
        if (p.parent != 0) result.scene.setParent(p.runtime, result.idMap[p.parent]);
    }

    // Pass 3: components.
    for (const auto& p : pending) {
        const Json& e = *p.json;
        const Json* comps = e.find("components");
        if (!comps) continue;
        if (!comps->isObject()) {
            result.warnings.push_back("entity " + std::to_string(p.id) +
                                      " components is not an object, ignored");
            continue;
        }
        MeshRenderer renderer;
        bool hasMesh = false;
        bool hasMaterial = false;
        bool sawMesh = false;    // mesh component present (terrain conflict)
        bool sawTerrain = false; // terrain component present (mesh conflict)
        std::set<std::string> seenV2; // duplicate v2 components are errors
        std::vector<Entity> importedRenderables;
        // Json objects preserve file order, but material/mesh/terrain must
        // combine regardless of order: all three only fill `renderer`
        // here, and the MeshRenderer is attached after the loop.
        for (const auto& [type, comp] : comps->object) {
            if (isV2Component(type)) {
                if (sceneVersion < 2) {
                    result.errors.push_back(
                        "entity " + std::to_string(p.id) + " " + type +
                        " component requires scene version 2");
                    return result;
                }
                if (!seenV2.insert(type).second) {
                    result.errors.push_back("entity " + std::to_string(p.id) +
                                            " duplicate " + type + " component");
                    return result;
                }
            }
            if (type == "camera") {
                Camera cam;
                cam.fovYDegrees = numOr(&comp, "fov_y_deg", 60.0f);
                cam.nearPlane = numOr(&comp, "near", 0.1f);
                cam.farPlane = numOr(&comp, "far", 1000.0f);
                if (cam.fovYDegrees <= 1 || cam.fovYDegrees >= 179) {
                    result.warnings.push_back("camera fov_y_deg clamped to (1,179)");
                    cam.fovYDegrees = clampf(cam.fovYDegrees, 2.0f, 178.0f);
                }
                if (cam.nearPlane <= 0) {
                    result.warnings.push_back("camera near must be > 0, reset to 0.1");
                    cam.nearPlane = 0.1f;
                }
                if (cam.farPlane <= cam.nearPlane) {
                    result.warnings.push_back("camera far must be > near, reset to near*1000");
                    cam.farPlane = cam.nearPlane * 1000.0f;
                }
                // Camera looks along local -Z: derive target from world transform.
                Mat4 world = result.scene.worldMatrix(p.runtime);
                Vec3 eye = world.transformPoint(Vec3{});
                Vec3 fwd = world.transformDirection({0, 0, -1}).normalized();
                cam.target = eye + fwd * 10.0f;
                result.scene.registry().add<Camera>(p.runtime, cam);
                if (!result.cameraFound) {
                    result.camera = p.runtime;
                    result.cameraFound = true;
                }
            } else if (type == "light") {
                std::string lightType = "directional";
                if (const Json* lt = comp.find("type"); lt && lt->isString()) lightType = lt->str;
                Vec3 color{1, 1, 1};
                readVec3(comp.find("color"), color);
                float intensity = numOr(&comp, "intensity", 1.0f);
                if (intensity < 0) {
                    result.warnings.push_back("light intensity clamped to >= 0");
                    intensity = 0;
                }
                if (lightType == "directional") {
                    Mat4 world = result.scene.worldMatrix(p.runtime);
                    Vec3 dir = world.transformDirection({0, 0, -1}).normalized();
                    result.scene.registry().add<DirectionalLight>(
                        p.runtime, {dir, color, intensity});
                    result.lightCount++;
                } else if (lightType == "point") {
                    float range = numOr(&comp, "range", 10.0f);
                    result.scene.registry().add<PointLight>(
                        p.runtime, {color, intensity, range});
                    result.lightCount++;
                } else {
                    result.warnings.push_back("unknown light type ignored: " + lightType);
                }
            } else if (type == "mesh") {
                if (sawTerrain) {
                    result.errors.push_back(
                        "entity " + std::to_string(p.id) +
                        " mesh and terrain components conflict (terrain "
                        "provides the mesh)");
                    return result;
                }
                sawMesh = true;
                std::string kind;
                if (const Json* k = comp.find("kind"); k && k->isString()) kind = k->str;
                if (kind == "cube" || kind == "plane" || kind == "sphere") {
                    renderer.meshId = builtin(kind);
                    hasMesh = true;
                } else if (kind == "gltf") {
                    std::string path;
                    if (const Json* pp = comp.find("path"); pp && pp->isString()) path = pp->str;
                    if (isAbsolutePath(path)) {
                        result.errors.push_back("absolute gltf path rejected: " + path);
                        return result;
                    }
                    std::string fullPath = baseDirectory.empty()
                                               ? path
                                               : baseDirectory + "/" + path;
                    GltfLoadResult gltf = loadGltfFile(fullPath, result.scene);
                    for (const auto& w : gltf.warnings)
                        result.warnings.push_back("gltf " + path + ": " + w);
                    if (!gltf.ok) {
                        for (const auto& e : gltf.errors)
                            result.warnings.push_back("gltf " + path + " failed: " + e);
                        result.warnings.push_back(
                            "entity " + std::to_string(p.id) +
                            " gltf import failed, renders nothing: " + path);
                    } else {
                        for (Entity root : gltf.roots)
                            result.scene.setParent(root, p.runtime);
                        importedRenderables = gltf.renderables;
                        hasMesh = !importedRenderables.empty();
                    }
                } else {
                    result.warnings.push_back("unknown mesh kind ignored: " + kind);
                }
            } else if (type == "material") {
                if (sceneVersion >= 2) {
                    std::string err = parseMaterialV2(comp, renderer);
                    if (!err.empty()) {
                        result.errors.push_back("entity " +
                                                std::to_string(p.id) + " " + err);
                        return result;
                    }
                } else {
                    // v1: old lenient behavior, except emissive is v2-only.
                    if (comp.find("emissive") || comp.find("emissive_intensity")) {
                        result.errors.push_back(
                            "entity " + std::to_string(p.id) +
                            " material emissive fields require scene version 2");
                        return result;
                    }
                    Vec3 albedo;
                    if (readVec3(comp.find("albedo"), albedo)) renderer.baseColor = albedo;
                    float rough = numOr(&comp, "roughness", 0.5f);
                    float metal = numOr(&comp, "metallic", 0.0f);
                    if (rough < 0 || rough > 1 || metal < 0 || metal > 1)
                        result.warnings.push_back("roughness/metallic clamped to [0,1]");
                    renderer.roughness = clampf(rough, 0, 1);
                    renderer.metallic = clampf(metal, 0, 1);
                }
                hasMaterial = true;
            } else if (type == "particles") {
                ParticleEmitter emitter;
                std::string err = parseParticles(comp, emitter);
                if (!err.empty()) {
                    result.errors.push_back("entity " + std::to_string(p.id) +
                                            " " + err);
                    return result;
                }
                result.scene.registry().add<ParticleEmitter>(p.runtime, emitter);
                result.particleEmitterCount++;
            } else if (type == "terrain") {
                if (sawMesh) {
                    result.errors.push_back(
                        "entity " + std::to_string(p.id) +
                        " mesh and terrain components conflict (terrain "
                        "provides the mesh)");
                    return result;
                }
                sawTerrain = true;
                Heightmap heightmap;
                std::string err = parseTerrain(comp, baseDirectory, heightmap);
                if (!err.empty()) {
                    result.errors.push_back("entity " + std::to_string(p.id) +
                                            " " + err);
                    return result;
                }
                renderer.meshId = result.scene.addMesh(makeTerrainMesh(heightmap));
                hasMesh = true;
                result.terrains[p.runtime] = std::move(heightmap);
                result.terrainCount++;
            } else if (type == "audio") {
                AudioSource source;
                std::string err = parseAudio(comp, baseDirectory, result.audio, source);
                if (!err.empty()) {
                    result.errors.push_back("entity " + std::to_string(p.id) +
                                            " " + err);
                    return result;
                }
                result.scene.registry().add<AudioSource>(p.runtime, source);
                result.audioSourceCount++;
            } else if (type == "animation") {
                AnimationPlayer player;
                std::string err = parseAnimation(comp, result.animations, player);
                if (!err.empty()) {
                    result.errors.push_back("entity " + std::to_string(p.id) +
                                            " " + err);
                    return result;
                }
                result.scene.registry().add<AnimationPlayer>(p.runtime, player);
                result.animationCount++;
            } else if (type == "script") {
                ScriptComponent script;
                std::string err = parseScript(comp, baseDirectory, script);
                if (!err.empty()) {
                    result.errors.push_back("entity " + std::to_string(p.id) +
                                            " " + err);
                    return result;
                }
                result.scene.registry().add<ScriptComponent>(p.runtime, script);
                result.scriptCount++;
            } else if (type == "physics") {
                if (sceneVersion < 2) {
                    result.errors.push_back(
                        "entity " + std::to_string(p.id) +
                        " physics component requires scene version 2");
                    return result;
                }
                if (p.parent != 0) {
                    result.errors.push_back(
                        "entity " + std::to_string(p.id) +
                        " physics is root-entity only in contract v2 (parent " +
                        std::to_string(p.parent) + " set)");
                    return result;
                }
                RigidBody body;
                Collider collider;
                std::string err = parsePhysics(comp, body, collider);
                if (!err.empty()) {
                    result.errors.push_back("entity " + std::to_string(p.id) +
                                            " " + err);
                    return result;
                }
                result.scene.registry().add<RigidBody>(p.runtime, body);
                result.scene.registry().add<Collider>(p.runtime, collider);
                result.physicsBodyCount++;
            } else {
                result.warnings.push_back("unknown component ignored: " + type +
                                          " (entity " + std::to_string(p.id) + ")");
            }
        }
        if (!importedRenderables.empty()) {
            // Scene material component, when present, overrides glTF material.
            if (hasMaterial) {
                for (Entity e : importedRenderables) {
                    if (auto* r = result.scene.registry().get<MeshRenderer>(e)) {
                        r->baseColor = renderer.baseColor;
                        r->roughness = renderer.roughness;
                        r->metallic = renderer.metallic;
                        r->emissive = renderer.emissive;
                        r->emissiveIntensity = renderer.emissiveIntensity;
                    }
                }
            }
        } else if (hasMesh) result.scene.registry().add<MeshRenderer>(p.runtime, renderer);
        else if (hasMaterial)
            result.warnings.push_back("entity " + std::to_string(p.id) +
                                      " has material but no mesh");
    }

    result.entityCount = pending.size();
    result.ok = result.errors.empty();
    return result;
}

SceneLoadResult loadSceneFile(const std::string& path) {
    std::FILE* f = std::fopen(path.c_str(), "rb");
    if (!f) {
        SceneLoadResult r;
        r.errors.push_back("cannot open scene file: " + path);
        return r;
    }
    std::string text;
    char buf[8192];
    std::size_t n;
    while ((n = std::fread(buf, 1, sizeof(buf), f)) > 0) text.append(buf, n);
    std::fclose(f);
    std::size_t slash = path.find_last_of("/\\");
    std::string dir = slash == std::string::npos ? "" : path.substr(0, slash);
    return loadSceneJson(text, dir);
}

} // namespace engine
