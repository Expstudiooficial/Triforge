#pragma once
#include "triforge/preview_scene.hpp"
#include "engine/RendererHost.h"
#include <functional>
#include <memory>
namespace triforge::editor {
// The callback is the actual RendererHost::renderSceneToTexture in native
// builds. Headless unit tests inject a callback, not a purported GL context.
class DirectViewport {
public:
    using Render=std::function<engine::HostTexture(const engine::Scene&,engine::Entity,int,int,const engine::RenderSettings&)>;
    bool refresh(const Document&,int width,int height,const std::optional<OrbitCamera>&,const PreviewRenderOptions&,const Render&,std::string& error);
    const engine::HostTexture& texture() const{return texture_;}
    PreviewDiagnostics diagnostics() const;
    ViewportHit pick(double,double,std::uint64_t revision) const;
    std::optional<std::array<double,3>> worldPivot(EntityId,std::uint64_t revision) const;
    std::optional<TranslationGizmo> gizmo(EntityId,std::uint64_t revision) const;
    std::size_t sceneBuilds() const{return sceneBuilds_;}
    std::size_t cachedMeshIdentities() const{return meshIdentities_.size();}
private:
    std::shared_ptr<engine::SceneLoadResult> scene_;
    std::string sceneJson_;
    std::vector<engine::Mesh> meshIdentities_;
    engine::Entity authored_=engine::kInvalidEntity,transient_=engine::kInvalidEntity;
    engine::HostTexture texture_;
    std::optional<OrbitCamera> camera_;
    PreviewRenderOptions options_;
    std::uint64_t revision_=0;
    std::size_t sceneBuilds_=0;
    bool valid_=false,cacheHit_=false;
};
}
