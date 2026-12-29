#pragma once
#include "triforge/editor_camera.hpp"
#include "triforge/preview_quality.hpp"
#include "triforge/viewport_selection.hpp"
#include "engine/Renderer.h"
#include "engine/SceneLoader.h"
namespace triforge::editor {
// Shared runtime snapshot rules for CPU and direct OpenGL backends.
bool previewSceneJson(const Document&,std::string& serialized,std::string& error);
bool selectRuntimePreviewCamera(engine::SceneLoadResult&,engine::Entity authored,engine::Entity& transient,const std::optional<OrbitCamera>&);
engine::RenderSettings previewRenderSettings(const PreviewRenderOptions&);
ViewportHit pickPreviewGeometry(const engine::SceneLoadResult&,int width,int height,double u,double v);
std::optional<std::array<double,3>> previewWorldPivot(const engine::SceneLoadResult&,EntityId);
std::optional<TranslationGizmo> previewGizmo(const engine::SceneLoadResult&,int width,int height,EntityId,std::uint64_t revision);
}
