#include "triforge/software_viewport.hpp"
#include "triforge/preview_scene.hpp"
#include "engine/Renderer.h"
#include "engine/SceneLoader.h"
#ifdef TRIFORGE_HAS_ULTRA
#include "triforge/ultra_rendering.hpp"
#endif
#include <algorithm>
#include <cmath>
#include <limits>
#include <sstream>
#include <utility>
namespace triforge::editor {
bool SoftwareViewport::refresh(const Document& doc,int width,int height,std::string& error,const std::optional<OrbitCamera>& editorCamera,const PreviewRenderOptions& options){
    lastCacheHit_=false;
    if(!options.valid()){error="Invalid preview render options";return false;}
    if(width<1||height<1||width>2048||height>2048){error="Preview resolution outside supported 1–2048 range";return false;}
    if(editorCamera&&!editorCamera->valid()){error="Invalid editor camera";return false;}
    std::string serialized;if(!previewSceneJson(doc,serialized,error))return false;
    if(serialized==lastScene_&&editorCamera==lastCamera_&&options==lastOptions_&&width==frame_.width&&height==frame_.height&&!frame_.rgba.empty()){lastCacheHit_=true;error.clear();return true;}
    auto snapshot=std::make_shared<engine::SceneLoadResult>(engine::loadSceneJson(serialized));
    auto& loaded=*snapshot;engine::Entity transient=engine::kInvalidEntity;
    if(!selectRuntimePreviewCamera(loaded,loaded.camera,transient,editorCamera)){error=loaded.errors.empty()?"Scene requires a valid camera":loaded.errors.front();return false;}
    engine::RenderStats stats;
    engine::SoftwareRenderer renderer;
    auto settings=previewRenderSettings(options);
    engine::Image image;int ultraScale=0;
    if(options.ultra){
#ifdef TRIFORGE_HAS_ULTRA
#if defined(__ANDROID__)
        auto limits=triforge::runtime::UltraLimits::mobile();
#else
        auto limits=triforge::runtime::UltraLimits::desktop();
#endif
        auto ultra=triforge::runtime::renderUltraSoftware(loaded.scene,loaded.camera,width,height,settings,limits);
        if(!ultra.ok){error=ultra.error;return false;}
        image=std::move(ultra.image);stats=ultra.renderStats;stats.milliseconds=ultra.totalMilliseconds;ultraScale=ultra.plan.scale;
#else
        error="Ultra renderer not built";return false;
#endif
    }else image=renderer.render(loaded.scene,loaded.camera,width,height,&stats,settings);
    if(image.width!=width||image.height!=height||image.pixels.size()!=static_cast<std::size_t>(width)*height){error="Invalid renderer output";return false;}
    PreviewFrame next;
    next.width=width;next.height=height;next.ultraScale=ultraScale;next.ambientOcclusionApplied=stats.ambientOcclusionApplied;next.entityCount=loaded.entityCount;next.lightCount=loaded.lightCount;
    next.entitiesDrawn=stats.entitiesDrawn;next.triangles=stats.trianglesDrawn;next.milliseconds=stats.milliseconds;next.shadowsRendered=stats.shadowMapRendered;next.postApplied=stats.postApplied;next.hdrTarget=stats.hdrTarget;
    next.warnings=std::move(loaded.warnings);next.revision=frame_.revision+1;
    next.rgba.reserve(image.pixels.size()*4);
    auto toByte=[](float v){if(!std::isfinite(v))return std::uint8_t{0};return static_cast<std::uint8_t>(std::clamp(v,0.f,1.f)*255.f+.5f);};
    for(const auto& pixel:image.pixels){next.rgba.push_back(toByte(pixel.x));next.rgba.push_back(toByte(pixel.y));next.rgba.push_back(toByte(pixel.z));next.rgba.push_back(255);}
    scene_=std::move(snapshot);frame_=std::move(next);lastScene_=std::move(serialized);lastCamera_=editorCamera;lastOptions_=options;error.clear();return true;
}

ViewportHit SoftwareViewport::pick(double u,double v,std::uint64_t revision) const{
    return scene_&&revision==frame_.revision?pickPreviewGeometry(*scene_,frame_.width,frame_.height,u,v):ViewportHit{};
}
std::optional<std::array<double,3>> SoftwareViewport::worldPivot(EntityId id,std::uint64_t revision) const{
    if(!scene_||revision!=frame_.revision)return {};
    return previewWorldPivot(*scene_,id);
}
std::optional<TranslationGizmo> SoftwareViewport::translationGizmo(EntityId id,std::uint64_t revision) const{
    if(!scene_||revision!=frame_.revision)return {};
    return previewGizmo(*scene_,frame_.width,frame_.height,id,revision);
}
}
