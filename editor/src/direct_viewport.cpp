#include "triforge/direct_viewport.hpp"
#include <algorithm>
#include <cmath>
namespace triforge::editor {
namespace {
bool sameVec(engine::Vec3 a,engine::Vec3 b){return a.x==b.x&&a.y==b.y&&a.z==b.z;}
bool sameMesh(const engine::Mesh& a,const engine::Mesh& b){
    return a.name==b.name&&a.indices==b.indices&&a.vertices.size()==b.vertices.size()&&
        std::equal(a.vertices.begin(),a.vertices.end(),b.vertices.begin(),[](const auto& x,const auto& y){
            return sameVec(x.position,y.position)&&sameVec(x.normal,y.normal)&&sameVec(x.color,y.color)&&x.uv.x==y.uv.x&&x.uv.y==y.uv.y;
        });
}
}
bool DirectViewport::refresh(const Document& doc,int width,int height,const std::optional<OrbitCamera>& camera,
                             const PreviewRenderOptions& options,const Render& render,std::string& error){
    cacheHit_=false;error.clear();
    auto fail=[&](std::string msg){valid_=false;texture_={};error=std::move(msg);return false;};
    if(options.ultra)return fail("Ultra uses the CPU supersampling path");
    if(width<1||height<1||width>2048||height>2048||!options.valid()||(camera&&!camera->valid())||!render)
        return fail("Invalid direct preview request");
    std::string json;if(!previewSceneJson(doc,json,error))return fail(error);
    if(valid_&&scene_&&json==sceneJson_&&camera==camera_&&options==options_&&width==texture_.width&&height==texture_.height){
        cacheHit_=true;return true;
    }
    if(!scene_||json!=sceneJson_){
        auto candidate=std::make_shared<engine::SceneLoadResult>(engine::loadSceneJson(json));
        if(!candidate->ok)return fail(candidate->errors.empty()?"Cannot load direct preview scene":candidate->errors.front());
        // Current editor scene contract supports only built-ins for direct
        // preview. Reuse an existing GL mesh UID/version ONLY if every
        // vertex/index equals the old immutable geometry. This bounds mesh
        // uploads as transforms/materials change, even after delete/re-add.
        if(candidate->scene.meshCount()>3||candidate->scene.textureCount()!=0)return fail("Direct preview supports built-in meshes only");
        auto known=meshIdentities_;
        for(std::size_t n=0;n<candidate->scene.meshCount();++n){
            auto* mesh=candidate->scene.mesh(static_cast<int>(n));if(!mesh)return fail("Missing built-in mesh");
            const auto existing=std::find_if(known.begin(),known.end(),[&](const auto& other){return sameMesh(other,*mesh);});
            if(existing!=known.end()){
                auto* edit=candidate->scene.meshMutable(static_cast<int>(n));edit->uid=existing->uid;edit->version=existing->version;
            }else{
                if(known.size()>=3)return fail("Direct preview mesh identity budget exceeded");
                known.push_back(*mesh);
            }
        }
        meshIdentities_=std::move(known);authored_=candidate->camera;transient_=engine::kInvalidEntity;
        scene_=std::move(candidate);sceneJson_=std::move(json);++sceneBuilds_;
    }
    if(!selectRuntimePreviewCamera(*scene_,authored_,transient_,camera))return fail("Scene requires a valid camera");
    auto result=render(scene_->scene,scene_->camera,width,height,previewRenderSettings(options));
    if(!result.ok||!result.textureId||result.width!=width||result.height!=height||!result.flipY)
        return fail(result.error.empty()?"Invalid direct FBO texture":result.error);
    texture_=std::move(result);camera_=camera;options_=options;valid_=true;++revision_;return true;
}
PreviewDiagnostics DirectViewport::diagnostics() const{
    if(!valid_)return {};
    const auto& s=texture_.stats;
    return {texture_.width,texture_.height,s.milliseconds,s.trianglesDrawn,s.entitiesDrawn,s.shadowMapRendered,cacheHit_,revision_,s.postApplied,s.hdrTarget,true};
}
ViewportHit DirectViewport::pick(double u,double v,std::uint64_t revision) const{
    return valid_&&scene_&&revision==revision_?pickPreviewGeometry(*scene_,texture_.width,texture_.height,u,v):ViewportHit{};
}
std::optional<std::array<double,3>> DirectViewport::worldPivot(EntityId id,std::uint64_t revision) const{
    if(!valid_||!scene_||revision!=revision_)return {};
    return previewWorldPivot(*scene_,id);
}
std::optional<TranslationGizmo> DirectViewport::gizmo(EntityId id,std::uint64_t revision) const{
    if(!valid_||!scene_||revision!=revision_)return {};
    return previewGizmo(*scene_,texture_.width,texture_.height,id,revision);
}
}
