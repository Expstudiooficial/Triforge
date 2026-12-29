#pragma once
#include "triforge/editor_document.hpp"
#include "triforge/editor_camera.hpp"
#include "triforge/preview_quality.hpp"
#include "triforge/viewport_selection.hpp"
#include <cstdint>
#include <memory>
namespace engine { struct SceneLoadResult; }
#include <string>
#include <vector>

namespace triforge::editor {
struct PreviewFrame {
    int width=0,height=0;
    std::vector<std::uint8_t> rgba;
    std::size_t entityCount=0,lightCount=0,entitiesDrawn=0,triangles=0;
    double milliseconds=0;
    bool shadowsRendered=false,postApplied=false,hdrTarget=false;
    int ultraScale=0;
    bool ambientOcclusionApplied=false;
    std::vector<std::string> warnings;
    std::uint64_t revision=0;
};
// Optional bridge: export editor's document to runtime scene contract in memory,
// render via Muse's existing CPU rasterizer, expose RGBA8 to the host.
// Explicitly does not load external assets until an asset-root policy is wired.
class SoftwareViewport {
public:
    bool refresh(const Document&,int width,int height,std::string& error,const std::optional<OrbitCamera>& editorCamera={},const PreviewRenderOptions& options={});
    const PreviewFrame& frame() const noexcept {return frame_;}
    PreviewDiagnostics diagnostics() const noexcept{
        return {frame_.width,frame_.height,frame_.milliseconds,frame_.triangles,frame_.entitiesDrawn,frame_.shadowsRendered,lastCacheHit_,frame_.revision,frame_.postApplied,frame_.hdrTarget,false,frame_.ultraScale,frame_.ambientOcclusionApplied};
    }
    // Normalized top-left image coordinates in [0,1). Revision must match displayed frame.
    ViewportHit pick(double u,double v,std::uint64_t displayedRevision) const;
    std::optional<std::array<double,3>> worldPivot(EntityId,std::uint64_t displayedRevision) const;
    std::optional<TranslationGizmo> translationGizmo(EntityId,std::uint64_t displayedRevision) const;
private:
    std::string lastScene_;
    std::shared_ptr<engine::SceneLoadResult> scene_;
    std::optional<OrbitCamera> lastCamera_;
    PreviewFrame frame_;
    PreviewRenderOptions lastOptions_;
    bool lastCacheHit_=false;
};
}
