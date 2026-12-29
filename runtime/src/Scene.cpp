#include "engine/Scene.h"
#include <atomic>

namespace engine {

Mesh makeCube(float size) {
    float h = size * 0.5f;
    Mesh m;
    m.name = "cube";
    // 6 faces, 4 verts each, outward normals, counter-clockwise from outside.
    struct Face { Vec3 n; Vec3 v[4]; };
    const Face faces[6] = {
        {{0, 0, 1},  {{-h,-h, h}, { h,-h, h}, { h, h, h}, {-h, h, h}}},   // front
        {{0, 0, -1}, {{ h,-h,-h}, {-h,-h,-h}, {-h, h,-h}, { h, h,-h}}},   // back
        {{1, 0, 0},  {{ h,-h, h}, { h,-h,-h}, { h, h,-h}, { h, h, h}}},   // right
        {{-1, 0, 0}, {{-h,-h,-h}, {-h,-h, h}, {-h, h, h}, {-h, h,-h}}},   // left
        {{0, 1, 0},  {{-h, h, h}, { h, h, h}, { h, h,-h}, {-h, h,-h}}},   // top
        {{0, -1, 0}, {{-h,-h,-h}, { h,-h,-h}, { h,-h, h}, {-h,-h, h}}},   // bottom
    };
    const Vec2 faceUv[4] = {{0, 1}, {1, 1}, {1, 0}, {0, 0}}; // v=0 top
    for (const auto& f : faces) {
        auto base = static_cast<std::uint32_t>(m.vertices.size());
        for (int i = 0; i < 4; ++i) m.vertices.push_back({f.v[i], f.n, faceUv[i]});
        m.indices.insert(m.indices.end(), {base, base + 1, base + 2, base, base + 2, base + 3});
    }
    return m;
}

Mesh makePlane(float size) {
    float h = size * 0.5f;
    Mesh m;
    m.name = "plane";
    Vec3 n{0, 1, 0};
    m.vertices = {{{-h, 0, h}, n, {0, 1}}, {{h, 0, h}, n, {1, 1}},
                  {{h, 0, -h}, n, {1, 0}}, {{-h, 0, -h}, n, {0, 0}}};
    m.indices = {0, 1, 2, 0, 2, 3};
    return m;
}

Mesh makeSphere(float radius, int segments, int rings) {
    Mesh m;
    m.name = "sphere";
    for (int ring = 0; ring <= rings; ++ring) {
        float phi = kPi * static_cast<float>(ring) / rings; // 0..pi from +Y
        for (int seg = 0; seg <= segments; ++seg) {
            float theta = 2.0f * kPi * static_cast<float>(seg) / segments;
            Vec3 n{std::sin(phi) * std::cos(theta), std::cos(phi),
                   std::sin(phi) * std::sin(theta)};
            Vec2 uv{static_cast<float>(seg) / segments,
                    static_cast<float>(ring) / rings};
            m.vertices.push_back({n * radius, n, uv});
        }
    }
    int stride = segments + 1;
    for (int ring = 0; ring < rings; ++ring) {
        for (int seg = 0; seg < segments; ++seg) {
            auto a = static_cast<std::uint32_t>(ring * stride + seg);
            auto b = a + 1;
            auto c = a + static_cast<std::uint32_t>(stride);
            auto d = c + 1;
            // Outward-facing winding for the renderer's screen-space rule.
            m.indices.insert(m.indices.end(), {a, b, c, b, d, c});
        }
    }
    return m;
}

namespace {
std::uint64_t nextUid() {
    static std::atomic<std::uint64_t> counter{1};
    return counter.fetch_add(1);
}
} // namespace

int Scene::addMesh(Mesh mesh) {
    if (mesh.uid == 0) mesh.uid = nextUid();
    meshes_.push_back(std::move(mesh));
    return static_cast<int>(meshes_.size()) - 1;
}
Mesh* Scene::meshMutable(int id) {
    if (id < 0 || static_cast<std::size_t>(id) >= meshes_.size()) return nullptr;
    Mesh& m = meshes_[static_cast<std::size_t>(id)];
    ++m.version;
    return &m;
}
void Scene::touchMesh(int id) {
    if (id >= 0 && static_cast<std::size_t>(id) < meshes_.size())
        ++meshes_[static_cast<std::size_t>(id)].version;
}
int Scene::addTexture(Texture texture) {
    if (texture.uid == 0) texture.uid = nextUid();
    textures_.push_back(std::move(texture));
    return static_cast<int>(textures_.size()) - 1;
}
const Texture* Scene::texture(int id) const {
    if (id < 0 || static_cast<std::size_t>(id) >= textures_.size()) return nullptr;
    return &textures_[static_cast<std::size_t>(id)];
}
Texture* Scene::textureMutable(int id) {
    if (id < 0 || static_cast<std::size_t>(id) >= textures_.size()) return nullptr;
    Texture& tex = textures_[static_cast<std::size_t>(id)];
    ++tex.version;
    return &tex;
}
const Mesh* Scene::mesh(int id) const {
    if (id < 0 || static_cast<std::size_t>(id) >= meshes_.size()) return nullptr;
    return &meshes_[static_cast<std::size_t>(id)];
}
Entity Scene::createEntity(Vec3 position) {
    Entity e = registry_.create();
    Transform t;
    t.position = position;
    registry_.add<Transform>(e, t);
    return e;
}
void Scene::setParent(Entity child, Entity parent) {
    if (auto* t = registry_.get<Transform>(child)) t->parent = parent;
}
Mat4 Scene::localMatrix(Entity e) const {
    const Transform* t = registry_.get<Transform>(e);
    if (!t) return Mat4::identity();
    return Mat4::translation(t->position) * Mat4::rotation(t->rotation) * Mat4::scaling(t->scale);
}
Mat4 Scene::worldMatrix(Entity e) const {
    Mat4 result = localMatrix(e);
    Entity parent = kInvalidEntity;
    if (const Transform* t = registry_.get<Transform>(e)) parent = t->parent;
    int guard = 0;
    while (parent != kInvalidEntity && guard++ < 1024) {
        result = localMatrix(parent) * result;
        const Transform* pt = registry_.get<Transform>(parent);
        parent = pt ? pt->parent : kInvalidEntity;
    }
    return result;
}

} // namespace engine
