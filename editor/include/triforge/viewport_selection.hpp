#pragma once
#include "triforge/editor_document.hpp"

namespace triforge::editor {
// valid=false means the displayed frame is stale/unavailable or coordinates invalid.
// valid=true with no entity means background; clear selection.
struct ViewportHit {
    bool valid=false;
    std::optional<EntityId> entity;
};
struct ViewportPoint { double u=0,v=0; };
struct ProjectedAxis { bool visible=false; ViewportPoint unitEnd; double unitW=0; };
struct TranslationGizmo {
    EntityId id=0;
    std::uint64_t revision=0;
    ViewportPoint pivot;
    double pivotW=0,nearPlane=0;
    std::array<ProjectedAxis,3> axes;
};
// Converts a pointer displacement projected onto an axis to parent-local units.
// Uses perspective-correct homogeneous endpoints; no mutation and no renderer dependency.
std::optional<double> translationAxisDelta(const TranslationGizmo&,unsigned axis,
                                           double du,double dv,double viewportWidth,double viewportHeight);

enum class TransformTool { Move, Rotate, Scale };
// Move is a perspective-correct parent-local axis displacement. Rotate and
// Scale are linear screen-space axis sliders for local Euler/scale channels.
std::optional<Transform> gizmoTransform(const TranslationGizmo&,unsigned axis,TransformTool,
                                       const Transform& original,double du,double dv,
                                       double viewportWidth,double viewportHeight,bool snap);
}
