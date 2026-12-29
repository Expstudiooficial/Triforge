#pragma once
#include "triforge/scene_components.hpp"
#include <array>
#include <cstdint>
#include <iosfwd>
#include <optional>
#include <string>
#include <vector>
#include <utility>

namespace triforge::editor {
using EntityId = std::uint64_t;
struct Transform {
    std::array<double,3> position{0,0,0};
    std::array<double,3> rotationDegrees{0,0,0};
    std::array<double,3> scale{1,1,1};
    bool operator==(const Transform&) const = default;
};
struct Entity {
    EntityId id{};
    std::optional<EntityId> parent;
    std::string name;
    Transform transform;
    Components components;
    bool operator==(const Entity&) const = default;
};

// Editor-authoring model, independent of the runtime ECS and GPU.
// Parent-relative transforms; reparenting preserves local (not world) transforms.
class Document {
public:
    const std::vector<Entity>& entities() const noexcept { return entities_; }
    const Entity* find(EntityId id) const noexcept;
    std::optional<EntityId> selection() const noexcept { return selection_; }
    bool select(std::optional<EntityId>);
    std::optional<EntityId> create(std::string name, std::optional<EntityId> parent = {}, const Transform& transform = {}, const Components& components = {});
    bool rename(EntityId, std::string);
    bool setTransform(EntityId, const Transform&);
    bool setComponents(EntityId, const Components&);
    bool updateProperties(EntityId, std::string name, const Transform&, const Components&);
    // Atomic bounded property-only batch; parent/ID changes are rejected.
    // One undo snapshot for all changes, selection and IDs remain unchanged.
    bool updatePropertiesBatch(const std::vector<Entity>& changes);
    bool reparent(EntityId, std::optional<EntityId>);
    bool eraseSubtree(EntityId);
    std::optional<EntityId> duplicateSubtree(EntityId);
    // Creates an isolated, history-free document for simulation rendering.
    std::optional<Document> simulationCopy(const std::vector<std::pair<EntityId,Transform>>& overrides) const;
    bool undo();
    bool redo();
    bool canUndo() const noexcept { return !undo_.empty(); }
    bool canRedo() const noexcept { return !redo_.empty(); }
    // A provisional self-contained editor project format, not runtime interchange.
    bool save(std::ostream&) const;
    bool load(std::istream&, std::string& error);
private:
    struct Snapshot { std::vector<Entity> entities; std::optional<EntityId> selection; };
    static constexpr std::size_t historyLimit = 32;
    static constexpr std::size_t entityLimit = 100000;
    Entity* mutableFind(EntityId) noexcept;
    Snapshot snapshot() const;
    void restore(Snapshot&&);
    void record();
    bool owns(EntityId id) const noexcept { return find(id) != nullptr; }
    static bool validName(const std::string&);
    static bool validTransform(const Transform&);
    std::vector<EntityId> subtree(EntityId) const;
    std::vector<Entity> entities_;
    std::optional<EntityId> selection_;
    EntityId nextId_ = 1; // Never reuse an ID on undo/redo within this session.
    std::vector<Snapshot> undo_, redo_;
};
}
