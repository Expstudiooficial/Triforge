#include "triforge/preview_scene.hpp"
#include "triforge/runtime_export.hpp"
#include <algorithm>
#include <cmath>
#include <limits>
#include <sstream>
namespace triforge::editor {
bool previewSceneJson(const Document& doc,std::string& serialized,std::string& error){
    for(const auto& e:doc.entities())
        if(e.components.mesh&&e.components.mesh->kind==MeshKind::Gltf){error="External asset preview requires a project asset root";return false;}
    std::ostringstream json;
    if(!exportRuntimeScene(doc,"Editor viewport",json,error))return false;
    serialized=json.str();return true;
}
bool selectRuntimePreviewCamera(engine::SceneLoadResult& loaded,engine::Entity authored,engine::Entity& transient,const std::optional<OrbitCamera>& view){
    if(!loaded.ok)return false;
    if(!view){loaded.camera=authored;loaded.cameraFound=authored!=engine::kInvalidEntity;return loaded.cameraFound;}
    if(!view->valid())return false;
    const auto eye=view->eye(),target=view->target;
    if(transient==engine::kInvalidEntity)transient=loaded.scene.createEntity();
    auto* transform=loaded.scene.registry().get<engine::Transform>(transient);
    if(!transform)return false;
    transform->position={float(eye[0]),float(eye[1]),float(eye[2])};
    engine::Camera camera;camera.fovYDegrees=60;camera.nearPlane=.05f;camera.farPlane=2000;
    camera.target={float(target[0]),float(target[1]),float(target[2])};
    loaded.scene.registry().add<engine::Camera>(transient,camera);
    loaded.camera=transient;loaded.cameraFound=true;return true;
}
engine::RenderSettings previewRenderSettings(const PreviewRenderOptions& options){
    engine::RenderSettings settings;
    settings.shading=options.pbr?engine::ShadingModel::Pbr:engine::ShadingModel::Lambert;
    settings.shadows=options.shadows;settings.proceduralSky=options.sky;
    settings.shadowMapSize=options.shadowMapSize;settings.exposure=options.exposure;
    settings.bloom=options.post.bloom;settings.bloomThreshold=options.post.bloomThreshold;
    settings.bloomIntensity=options.post.bloomIntensity;settings.fxaa=options.post.fxaa;
    settings.vignette=options.post.vignette;settings.saturation=options.post.saturation;settings.contrast=options.post.contrast;
    return settings;
}
ViewportHit pickPreviewGeometry(const engine::SceneLoadResult& loaded,int width,int height,double u,double v){
    if(!loaded.ok||!loaded.cameraFound||width<1||height<1||!std::isfinite(u)||!std::isfinite(v)||u<0||u>=1||v<0||v>=1)return {};
    const int x=std::min(width-1,static_cast<int>(u*width));
    const int y=std::min(height-1,static_cast<int>(v*height));
    const auto& scene=loaded.scene;
    const auto& registry=scene.registry();
    const auto* camera=registry.get<engine::Camera>(loaded.camera);
    const auto* transform=registry.get<engine::Transform>(loaded.camera);
    if(!camera||!transform)return {};
    const auto eye=scene.worldMatrix(loaded.camera).transformPoint({});
    const auto view=engine::Mat4::lookAt(eye,camera->target,{0,1,0});
    const auto proj=engine::Mat4::perspective(engine::radians(camera->fovYDegrees),
                        static_cast<float>(width)/height,camera->nearPlane,camera->farPlane);
    const auto vp=proj*view;
    const engine::Vec2 p{static_cast<float>(x),static_cast<float>(y)};
    auto edge=[](engine::Vec2 a,engine::Vec2 b,engine::Vec2 point){
        return (point.x-a.x)*(b.y-a.y)-(point.y-a.y)*(b.x-a.x);
    };
    float depth=std::numeric_limits<float>::infinity();
    engine::Entity winner=engine::kInvalidEntity;
    registry.each<engine::MeshRenderer>([&](engine::Entity entity,const engine::MeshRenderer& mr){
        const auto world=scene.worldMatrix(entity);
        const auto* mesh=scene.mesh(engine::detail::selectRenderMeshId(scene,mr,eye,world.transformPoint({}),1.f));if(!mesh)return;
        for(std::size_t i=0;i+2<mesh->indices.size();i+=3){
            engine::Vec2 screen[3];float z[3];bool valid=true;
            for(int k=0;k<3;++k){
                const auto index=mesh->indices[i+k];
                if(index>=mesh->vertices.size()){valid=false;break;}
                const auto worldPos=world.transformPoint(mesh->vertices[index].position);
                const auto clip=vp*engine::Vec4(worldPos,1);
                // Current software renderer skips each triangle crossing near plane.
                if(!std::isfinite(clip.w)||clip.w<=camera->nearPlane){valid=false;break;}
                const float inverseW=1/clip.w;
                const float nx=clip.x*inverseW,ny=clip.y*inverseW;
                z[k]=clip.z*inverseW;
                if(!std::isfinite(nx)||!std::isfinite(ny)||!std::isfinite(z[k])){valid=false;break;}
                screen[k]={(nx*.5f+.5f)*(width-1),(.5f-ny*.5f)*(height-1)};
            }
            if(!valid)continue;
            const float area=edge(screen[0],screen[1],screen[2]);
            if(!std::isfinite(area)||area<=0)continue;
            const float a=edge(screen[1],screen[2],p)/area,b=edge(screen[2],screen[0],p)/area,c=edge(screen[0],screen[1],p)/area;
            if(a<0||b<0||c<0)continue;
            const float candidate=a*z[0]+b*z[1]+c*z[2];
            if(candidate<depth){depth=candidate;winner=entity;}
        }
    });
    if(winner==engine::kInvalidEntity)return {true,std::nullopt};
    for(const auto& [id,runtime]:loaded.idMap)if(runtime==winner)return {true,id};
    // Imported runtime-only children have no editor ID; external previews remain disabled.
    return {true,std::nullopt};
}

std::optional<std::array<double,3>> previewWorldPivot(const engine::SceneLoadResult& loaded,EntityId id){
    if(!loaded.ok)return {};
    const auto found=loaded.idMap.find(id);if(found==loaded.idMap.end())return {};
    const auto p=loaded.scene.worldMatrix(found->second).transformPoint({});
    if(!std::isfinite(p.x)||!std::isfinite(p.y)||!std::isfinite(p.z))return {};
    return std::array<double,3>{p.x,p.y,p.z};
}
std::optional<TranslationGizmo> previewGizmo(const engine::SceneLoadResult& loaded,int width,int height,EntityId id,std::uint64_t revision){
    if(!loaded.ok||!loaded.cameraFound||width<1||height<1)return {};
    const auto found=loaded.idMap.find(id);if(found==loaded.idMap.end())return {};
    const auto& scene=loaded.scene;const auto& reg=scene.registry();
    const auto* t=reg.get<engine::Transform>(found->second);
    const auto* camera=reg.get<engine::Camera>(loaded.camera);
    if(!t||!camera||found->second==loaded.camera)return {};
    const auto eye=scene.worldMatrix(loaded.camera).transformPoint({});
    const auto view=engine::Mat4::lookAt(eye,camera->target,{0,1,0});
    const auto proj=engine::Mat4::perspective(engine::radians(camera->fovYDegrees),
                     static_cast<float>(width)/height,camera->nearPlane,camera->farPlane);
    const auto vp=proj*view;
    const auto pivot=scene.worldMatrix(found->second).transformPoint({});
    const auto parent=t->parent==engine::kInvalidEntity?engine::Mat4::identity():scene.worldMatrix(t->parent);
    auto project=[&](engine::Vec3 p,ViewportPoint& out,double& w){
        const auto clip=vp*engine::Vec4(p,1);w=clip.w;
        if(!std::isfinite(w)||w<=camera->nearPlane)return false;
        out={.5+.5*clip.x/w,.5-.5*clip.y/w};return std::isfinite(out.u)&&std::isfinite(out.v);
    };
    TranslationGizmo g;g.id=id;g.revision=revision;g.nearPlane=camera->nearPlane;
    if(!project(pivot,g.pivot,g.pivotW)||g.pivot.u<0||g.pivot.u>1||g.pivot.v<0||g.pivot.v>1)return {};
    const engine::Vec3 localAxes[]={{1,0,0},{0,1,0},{0,0,1}};
    for(unsigned i=0;i<3;i++){
        auto endpoint=pivot+parent.transformDirection(localAxes[i]);
        auto& axis=g.axes[i];axis.visible=project(endpoint,axis.unitEnd,axis.unitW);
        if(axis.visible){
            double x=(axis.unitEnd.u-g.pivot.u)*width,y=(axis.unitEnd.v-g.pivot.v)*height;
            axis.visible=std::isfinite(x)&&std::isfinite(y)&&x*x+y*y>=9;
        }
    }
    return g;
}

}
