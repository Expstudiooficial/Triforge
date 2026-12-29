#pragma once
#include "engine/Math.h"
#include <any>
#include <cstdint>
#include <functional>
#include <typeindex>
#include <unordered_map>
#include <vector>

namespace engine {

using Entity = std::uint32_t;
constexpr Entity kInvalidEntity = 0;

// ---- Built-in components -------------------------------------------------
struct Transform {
    Vec3 position{};
    Quaternion rotation = Quaternion::identity();
    Vec3 scale{1, 1, 1};
    Entity parent = kInvalidEntity;
};
struct MeshRenderer {
    int meshId = -1;                 // index into Scene mesh library
    Vec3 baseColor{0.8f, 0.8f, 0.8f};
    float roughness = 0.5f;          // PBR material (v0.4 shading)
    float metallic = 0.0f;
    int albedoTextureId = -1;        // index into Scene texture library, -1 = none
    Vec2 uvScale{1, 1};              // texture tiling multiplier
    // Distance LOD (v0.8): when the entity's world origin is farther than
    // lodDistance (world units, scaled by RenderSettings::lodDistanceScale)
    // from the camera, renderers draw lodMeshId instead of meshId in the
    // main pass. lodDistance <= 0 or an invalid lodMeshId disables LOD.
    // The shadow pass always casts the full-detail meshId. Typical use:
    // terrain props (trees/rocks) with a cheap impostor/low-poly mesh.
    int lodMeshId = -1;              // index into Scene mesh library, -1 = none
    float lodDistance = 0.0f;        // 0 = never switch to the LOD mesh
    // Emissive material data (contract v2): linear RGB, components may
    // exceed 1 for HDR bloom. Renderers add emissive * emissiveIntensity
    // to the shaded color. Defaults (black, intensity 1) = no emission,
    // so pre-v2 scenes and aggregate initializers are unchanged.
    Vec3 emissive{0.0f, 0.0f, 0.0f};
    float emissiveIntensity = 1.0f;
};
struct DirectionalLight {
    Vec3 direction{-0.5f, -1.0f, -0.3f}; // direction light travels
    Vec3 color{1, 1, 1};
    float intensity = 1.0f;
};
struct PointLight {
    Vec3 color{1, 1, 1};
    float intensity = 1.0f;
    float range = 10.0f;
};
struct Camera {
    float fovYDegrees = 60.0f;
    float nearPlane = 0.1f;
    float farPlane = 100.0f;
    Vec3 target{0, 0, 0};
};

// ---- Registry -------------------------------------------------------------
// Simple, correct-first ECS: one hash map per component type.
// v0.2+ can swap storage for archetypes/sparse sets behind this interface.
class Registry {
public:
    Entity create();
    void destroy(Entity e);
    bool alive(Entity e) const;
    std::size_t entityCount() const { return alive_.size(); }
    const std::vector<Entity>& entities() const { return aliveList_; }

    template <typename T>
    T& add(Entity e, T component = T{}) {
        auto& store = storage<T>();
        auto it = store.find(e);
        if (it != store.end()) { it->second = component; return it->second; }
        return store.emplace(e, std::move(component)).first->second;
    }
    template <typename T>
    T* get(Entity e) {
        auto& store = storage<T>();
        auto it = store.find(e);
        return it == store.end() ? nullptr : &it->second;
    }
    template <typename T>
    const T* get(Entity e) const {
        auto it = storages_.find(std::type_index(typeid(T)));
        if (it == storages_.end()) return nullptr;
        const auto& store = std::any_cast<const std::unordered_map<Entity, T>&>(it->second);
        auto found = store.find(e);
        return found == store.end() ? nullptr : &found->second;
    }
    template <typename T>
    bool has(Entity e) const { return get<T>(e) != nullptr; }
    template <typename T>
    bool remove(Entity e) { return storage<T>().erase(e) > 0; }
    template <typename T>
    std::size_t count() const {
        auto it = storages_.find(std::type_index(typeid(T)));
        if (it == storages_.end()) return 0;
        return std::any_cast<const std::unordered_map<Entity, T>&>(it->second).size();
    }
    // System iteration: calls fn(entity, component) for every owner of T.
    template <typename T>
    void each(const std::function<void(Entity, T&)>& fn) {
        for (auto& [e, c] : storage<T>()) fn(e, c);
    }
    template <typename T>
    void each(const std::function<void(Entity, const T&)>& fn) const {
        auto it = storages_.find(std::type_index(typeid(T)));
        if (it == storages_.end()) return;
        const auto& store = std::any_cast<const std::unordered_map<Entity, T>&>(it->second);
        for (const auto& [e, c] : store) fn(e, c);
    }

private:
    template <typename T>
    std::unordered_map<Entity, T>& storage() {
        auto key = std::type_index(typeid(T));
        auto it = storages_.find(key);
        if (it == storages_.end()) {
            it = storages_.emplace(key, std::unordered_map<Entity, T>{}).first;
            erasers_.push_back([](Registry& r, Entity e) {
                auto itr = r.storages_.find(std::type_index(typeid(T)));
                if (itr != r.storages_.end())
                    std::any_cast<std::unordered_map<Entity, T>&>(itr->second).erase(e);
            });
        }
        return std::any_cast<std::unordered_map<Entity, T>&>(it->second);
    }

    Entity nextId_ = 1;
    std::unordered_map<Entity, bool> alive_;
    std::vector<Entity> aliveList_;
    std::unordered_map<std::type_index, std::any> storages_;
    std::vector<std::function<void(Registry&, Entity)>> erasers_;
};

} // namespace engine
