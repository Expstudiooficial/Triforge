#pragma once
#include "engine/ECS.h"
#include "engine/Texture.h"
#include <cstdint>
#include <string>
#include <vector>

namespace engine {

struct Vertex {
    Vec3 position;
    Vec3 normal;
    Vec2 uv{}; // v=0 at top of texture image (glTF TEXCOORD_0 convention)
    Vec3 color{1, 1, 1}; // vertex color, multiplied into albedo (terrain)
};
struct Mesh {
    std::string name;
    std::vector<Vertex> vertices;
    std::vector<std::uint32_t> indices; // triangle list
    std::uint64_t uid = 0;     // assigned by Scene::addMesh when 0 (GPU cache key)
    std::uint64_t version = 1; // bump when geometry changes in place
    std::size_t triangleCount() const { return indices.size() / 3; }
};

Mesh makeCube(float size = 1.0f);
Mesh makePlane(float size = 10.0f);
Mesh makeSphere(float radius = 0.5f, int segments = 24, int rings = 16);

// Scene = ECS registry + mesh/texture libraries + hierarchy evaluation.
class Scene {
public:
    Registry& registry() { return registry_; }
    const Registry& registry() const { return registry_; }

    int addMesh(Mesh mesh);
    const Mesh* mesh(int id) const;
    // Mutable access for in-place edits; bumps the mesh version so GPU
    // caches re-upload. Prefer this over poking vertices directly.
    Mesh* meshMutable(int id);
    void touchMesh(int id); // mark geometry changed (cache invalidation)
    std::size_t meshCount() const { return meshes_.size(); }

    int addTexture(Texture texture);
    const Texture* texture(int id) const;
    Texture* textureMutable(int id); // bumps version like meshMutable
    std::size_t textureCount() const { return textures_.size(); }

    Entity createEntity(Vec3 position = {});
    void setParent(Entity child, Entity parent);
    Mat4 localMatrix(Entity e) const;
    Mat4 worldMatrix(Entity e) const; // walks parents, cycle-guarded

private:
    Registry registry_;
    std::vector<Mesh> meshes_;
    std::vector<Texture> textures_;
};

} // namespace engine
