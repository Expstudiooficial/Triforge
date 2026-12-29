#include "mobile_session.hpp"
#include "mobile_gles_resolve.hpp"
#include <chrono>
#include "triforge/scene_presets.hpp"
#include "triforge/preview_scene.hpp"
#include "triforge/ultra_rendering.hpp"
#include <algorithm>
#include <cmath>
#include <new>
#include <sstream>
#include <utility>
namespace triforge::mobile {
namespace fs=std::filesystem;
constexpr std::size_t kMaxProject=4u*1024u*1024u;
constexpr std::size_t kMaxEntities=1024;
Session::Session(fs::path file):workingFile_(std::move(file)){
    document_=ed::makeNeonStudio();
    std::error_code ec;
    auto s=fs::symlink_status(workingFile_,ec);
    if(ec&&ec!=std::errc::no_such_file_or_directory){saveBlocked_=true;status_="Cannot inspect saved project; autosave disabled";return;}
    if(fs::exists(s)){
        auto size=fs::file_size(workingFile_,ec);
        std::string error;
        if(!fs::is_regular_file(s)||ec||size>kMaxProject||!files_.load(document_,workingFile_,error)||document_.entities().size()>kMaxEntities){
            document_=ed::makeNeonStudio();saveBlocked_=true;status_="Saved project unreadable; original preserved. Import or choose a new project to recover.";
            return;
        }
        status_="Restored working scene";
    }else{
        save();
    }
}
bool Session::reject(std::string message){status_=std::move(message);return false;}
bool Session::save(){
    if(saveBlocked_)return reject("Original saved project preserved; import or choose a new project first.");
    // Refuse to overwrite with a project the mobile host could not reload.
    auto data=exportProject();if(!data)return false;
    std::string error;
    if(!files_.save(document_,workingFile_,error))return reject("Autosave failed: "+error);
    status_="Working scene saved";return true;
}
bool Session::changed(std::string_view message){
    if(!save()){status_=std::string(message)+"; "+status_;return true;}
    status_=std::string(message)+" · Saved";return true;
}
bool Session::select(ed::EntityId id){
    if(!document_.select(id ? std::optional<ed::EntityId>{id}:std::nullopt))return reject("Selection not found");
    status_=id?"Selected entity":"Selection cleared";return true;
}
bool Session::pick(double u,double v,std::uint64_t displayedRevision){
    if(displayedRevision!=displayRevision_)return reject("Preview changed; tap again");
    auto hit=activeGles_&&glesScene_?ed::pickPreviewGeometry(*glesScene_,glesFrame_.width,glesFrame_.height,u,v):
        activeUltra_&&ultraScene_?ed::pickPreviewGeometry(*ultraScene_,ultraFrame_.width,ultraFrame_.height,u,v):viewport_.pick(u,v,viewport_.frame().revision);
    if(!hit.valid)return reject("Preview changed; tap again");
    return select(hit.entity.value_or(0));
}
bool Session::orbit(double dx,double dy){
    if(!camera_.orbit(dx,dy))return reject("Invalid orbit");
    status_="Orbit camera";return true;
}
bool Session::zoom(double wheel){
    if(!camera_.zoom(wheel))return reject("Invalid zoom");
    status_="Zoom camera";return true;
}
bool Session::create(unsigned primitive){
    if(document_.entities().size()>=kMaxEntities)return reject("Mobile project entity limit reached");
    ed::Components c;ed::Transform t;t.position={0,1.2,0};
    std::string name;
    switch(primitive){
       case 0:name="Cube";c.mesh=ed::Mesh{ed::MeshKind::Cube,{}};break;
       case 1:name="Sphere";c.mesh=ed::Mesh{ed::MeshKind::Sphere,{}};break;
       case 2:name="Plane";c.mesh=ed::Mesh{ed::MeshKind::Plane,{}};t.position[1]=0;break;
       case 3:name="Point light";c.light=ed::Light{ed::LightKind::Point,{1,.85,.65},4,10};break;
       case 4:name="Empty";break;
       default:return reject("Unknown primitive");
    }
    if(c.mesh)c.material=ed::Material{{.28,.65,.82},.36,.1};
    auto id=document_.create(name,{},t,c);
    if(!id)return reject("Create failed");
    document_.select(*id);return changed("Created "+name);
}
bool Session::removeSelection(){
    auto id=document_.selection();if(!id||!document_.eraseSubtree(*id))return reject("No entity to delete");
    return changed("Deleted entity subtree");
}
bool Session::duplicateSelection(){
    auto id=document_.selection();if(!id)return reject("No entity to duplicate");
    // Calculate selected subtree before mutating, so the mobile entity cap holds.
    std::size_t size=0;
    for(const auto& e:document_.entities()){
        auto cursor=&e;
        while(cursor&&cursor->id!=*id)cursor=cursor->parent?document_.find(*cursor->parent):nullptr;
        if(cursor)++size;
    }
    if(size>kMaxEntities-document_.entities().size())return reject("Mobile project entity limit reached");
    auto result=document_.duplicateSubtree(*id);if(!result)return reject("Duplicate failed");
    document_.select(*result);return changed("Duplicated subtree");
}
bool Session::undo(){if(!document_.undo())return reject("Nothing to undo");return changed("Undo");}
bool Session::redo(){if(!document_.redo())return reject("Nothing to redo");return changed("Redo");}
bool Session::applyTransform(const ed::Transform& t){
    auto id=document_.selection();
    if(!id||!document_.setTransform(*id,t))return reject("Invalid transform or no selection");
    return changed("Transform applied");
}
bool Session::rename(std::string name){
    auto id=document_.selection();
    if(!id||!document_.rename(*id,std::move(name)))return reject("Invalid name or no selection");
    return changed("Renamed entity");
}
bool Session::quarantineInvalid(){
    if(!saveBlocked_)return true;
    std::error_code ec;
    if(!fs::is_regular_file(fs::symlink_status(workingFile_,ec))||ec)return reject("Cannot quarantine unreadable project");
    for(int i=0;i<32;++i){
        auto backup=workingFile_;backup+=".recovery-"+std::to_string(i);
        ec.clear();if(fs::exists(fs::symlink_status(backup,ec)))continue;
        fs::rename(workingFile_,backup,ec);
        if(ec)return reject("Could not preserve original project");
        saveBlocked_=false;return true;
    }
    return reject("No recovery name available");
}
bool Session::replace(ed::Document candidate,std::string_view message){
    if(!quarantineInvalid())return false;
    document_=std::move(candidate);camera_=ed::OrbitCamera{};return changed(message);
}
bool Session::preset(unsigned kind){
    if(kind>1)return reject("Unknown scene preset");
    return replace(kind==0?ed::makeNeonStudio():ed::makeMaterialStudio(),"New working scene");
}
bool Session::importProject(std::string_view bytes){
    if(bytes.empty()||bytes.size()>kMaxProject)return reject("Project exceeds 4 MiB limit or is empty");
    std::istringstream input{std::string(bytes)};ed::Document candidate;std::string error;
    if(!candidate.load(input,error))return reject("Import rejected: "+error);
    if(candidate.entities().size()>kMaxEntities)return reject("Mobile project entity limit reached");
    return replace(std::move(candidate),"Imported project");
}
std::optional<std::string> Session::exportProject(){
    std::ostringstream stream;
    if(!document_.save(stream)){reject("Project serialization failed");return {};}
    auto data=stream.str();if(data.size()>kMaxProject){reject("Project exceeds mobile 4 MiB limit");return {};}
    return data;
}
bool Session::refreshGles(int width,int height,unsigned quality){
    const auto started=std::chrono::steady_clock::now();
    ed::PostEffects post;post.bloom=quality!=0;post.fxaa=quality!=0;
    auto chosen=quality==0?ed::PreviewQuality::Draft:quality==1?ed::PreviewQuality::Balanced:ed::PreviewQuality::High;
    auto profile=ed::qualityProfile(chosen,.85f,post);
    width=std::min(width,quality==3?800:profile.width);
    height=std::min(height,quality==3?600:profile.height);
    std::string serialized;
    if(!ed::previewSceneJson(document_,serialized,glesError_))return false;
    if(glesScene_&&glesLastScene_==serialized&&glesLastCamera_==camera_&&glesQuality_==quality&&
       glesFrame_.width==width&&glesFrame_.height==height&&!glesFrame_.rgba.empty()){
        if(!activeGles_)glesFrame_.revision=++displayRevision_;
        activeGles_=true;activeUltra_=false;renderBackend_=glesBackend_;return true;
    }
    const bool newScene=!glesScene_||glesLastScene_!=serialized;
    auto snapshot=newScene?std::make_shared<engine::SceneLoadResult>(engine::loadSceneJson(serialized)):glesScene_;
    // Existing native shader supports at most four point lights. Keep the
    // CPU path for scenes it cannot faithfully render, without disabling
    // future eligible scenes.
    if(!snapshot->ok){glesError_="Scene load failed";return false;}
    if(snapshot->scene.registry().count<engine::PointLight>()>4){
        glesError_="scene exceeds GLES point-light capacity";return false;
    }
    auto transient=newScene?engine::kInvalidEntity:glesTransient_;
    if(!ed::selectRuntimePreviewCamera(*snapshot,snapshot->camera,transient,camera_)){
        glesError_="No usable preview camera";return false;
    }
    auto restoreCamera=[&](){if(!newScene&&glesScene_)ed::selectRuntimePreviewCamera(
        *glesScene_,glesScene_->camera,glesTransient_,glesLastCamera_);};
    auto style=ed::previewRenderSettings(profile.rendering);
    int rw=width,rh=height,scale=1;
    if(quality==3){
        auto limits=triforge::runtime::UltraLimits::mobile();limits.maxRenderPixels=1'920'000;
        auto plan=triforge::runtime::planUltra(width,height,limits);
        if(!plan.valid){restoreCamera();glesError_="Ultra resolution exceeds budget";return false;}
        rw=plan.renderWidth;rh=plan.renderHeight;scale=plan.scale;
        style=triforge::runtime::ultraSettings(plan,style);
    }
    // Runtime scene loading assigns new mesh identities: evict previous
    // buffers only on scene edit. Camera-only frames keep cached geometry.
    if(newScene)glesRenderer_.clearCache();
    auto result=glesRenderer_.renderToTexture(glesWindow_,snapshot->scene,snapshot->camera,rw,rh,style);
    if(!result.ok){
        restoreCamera();glesError_=result.error.empty()?"EGL frame unavailable":result.error;
        glesFailed_=true;return false;
    }
    std::vector<std::uint8_t> source;
    if(!glesRenderer_.readTexturePixels(glesWindow_,result.textureId,rw,rh,source,&glesError_)){
        restoreCamera();glesFailed_=true;return false;
    }
    ed::PreviewFrame next;
    if(!detail::resolveGlesReadback(source,rw,rh,scale,next.rgba)){
        restoreCamera();glesError_="Invalid GLES readback";glesFailed_=true;return false;
    }
    next.width=width;next.height=height;next.entityCount=snapshot->entityCount;next.lightCount=snapshot->lightCount;
    next.entitiesDrawn=result.stats.entitiesDrawn;next.triangles=result.stats.trianglesDrawn;
    next.shadowsRendered=result.stats.shadowMapRendered;next.postApplied=result.stats.postApplied;
    next.hdrTarget=result.stats.hdrTarget;next.ultraScale=quality==3?scale:0;
    next.ambientOcclusionApplied=result.stats.ambientOcclusionApplied;next.warnings=snapshot->warnings;
    renderBackend_="OpenGL ES: "+(result.renderer.empty()?std::string("unknown driver"):result.renderer);
    if(style.postEnabled()&&!next.hdrTarget)renderBackend_+=" (LDR target)";
    if(style.postEnabled()&&!next.postApplied)renderBackend_+=" (post unavailable)";
    if(quality==3)renderBackend_+=" (AO unavailable)";
    glesBackend_=renderBackend_;
    next.milliseconds=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-started).count();
    next.revision=++displayRevision_;
    glesFrame_=std::move(next);glesScene_=std::move(snapshot);glesTransient_=transient;
    glesLastScene_=std::move(serialized);glesLastCamera_=camera_;glesQuality_=quality;glesScale_=scale;
    activeGles_=true;activeUltra_=false;glesError_.clear();return true;
}
bool Session::refresh(int width,int height,unsigned quality){
    if(width<1||height<1||width>960||height>720||quality>3)return reject("Invalid mobile viewport settings");
    std::string cpuLabel="CPU rasterizer";
#if defined(__ANDROID__) || defined(TRIFORGE_MOBILE_EGL_TEST)
    if(!glesFailed_){
        try { if(refreshGles(width,height,quality))return true; }
        catch(const std::bad_alloc&) {
            // Optional GLES allocation failure: leave the old pick snapshot
            // consistent and use the existing bounded software path.
            if(glesScene_)ed::selectRuntimePreviewCamera(*glesScene_,glesScene_->camera,
                glesTransient_,glesLastCamera_);
            glesFailed_=true;glesError_="EGL allocation failed";
        }
    }
    cpuLabel="CPU fallback: "+(glesError_.empty()?std::string("EGL unavailable"):glesError_.substr(0,180));
#endif
    ed::PostEffects post;post.bloom=quality!=0;post.fxaa=quality!=0;
    if(quality==3){
        width=std::min(width,800);height=std::min(height,600);
        std::string serialized,error;
        if(!ed::previewSceneJson(document_,serialized,error))return reject("Preview unavailable: "+error);
        if(ultraScene_&&ultraLastScene_==serialized&&ultraLastCamera_==camera_&&ultraFrame_.width==width&&ultraFrame_.height==height){
            if(!activeUltra_)++displayRevision_;
            activeUltra_=true;activeGles_=false;renderBackend_=cpuLabel;return true;
        }
        auto snapshot=std::make_shared<engine::SceneLoadResult>(engine::loadSceneJson(serialized));
        engine::Entity transient=engine::kInvalidEntity;
        if(!ed::selectRuntimePreviewCamera(*snapshot,snapshot->camera,transient,camera_))return reject("No usable preview camera");
        auto style=ed::previewRenderSettings(ed::qualityProfile(ed::PreviewQuality::High,.85f,post).rendering);
        auto limits=triforge::runtime::UltraLimits::mobile();
        limits.maxRenderPixels=1'920'000;
        auto rendered=triforge::runtime::renderUltraSoftware(snapshot->scene,snapshot->camera,width,height,style,limits);
        if(!rendered.ok)return reject("Ultra unavailable: "+rendered.error);
        ed::PreviewFrame next;
        next.width=width;next.height=height;next.entityCount=snapshot->entityCount;next.lightCount=snapshot->lightCount;
        next.entitiesDrawn=rendered.renderStats.entitiesDrawn;next.triangles=rendered.renderStats.trianglesDrawn;
        next.milliseconds=rendered.totalMilliseconds;next.shadowsRendered=rendered.renderStats.shadowMapRendered;
        next.postApplied=rendered.renderStats.postApplied;next.hdrTarget=rendered.renderStats.hdrTarget;next.ultraScale=rendered.plan.scale;next.ambientOcclusionApplied=rendered.renderStats.ambientOcclusionApplied;
        next.warnings=std::move(snapshot->warnings);
        next.rgba.reserve(rendered.image.pixels.size()*4);
        auto toByte=[](float v){return static_cast<std::uint8_t>(triforge::runtime::finiteDisplay(v)*255.f+.5f);};
        for(const auto& pixel:rendered.image.pixels){next.rgba.push_back(toByte(pixel.x));next.rgba.push_back(toByte(pixel.y));next.rgba.push_back(toByte(pixel.z));next.rgba.push_back(255);}
        ultraFrame_=std::move(next);ultraScene_=std::move(snapshot);ultraScale_=rendered.plan.scale;
        ultraLastScene_=std::move(serialized);ultraLastCamera_=camera_;activeUltra_=true;activeGles_=false;
        renderBackend_=cpuLabel;ultraFrame_.revision=++displayRevision_;
        return true;
    }
    auto chosen=quality==0?ed::PreviewQuality::Draft:quality==1?ed::PreviewQuality::Balanced:ed::PreviewQuality::High;
    auto profile=ed::qualityProfile(chosen,.85f,post);
    // Hard caps are applied by the host; runtime controls are exactly from the editor.
    width=std::min(width,profile.width);height=std::min(height,profile.height);
    std::string error;
    const auto previous=viewport_.frame().revision;
    if(!viewport_.refresh(document_,width,height,error,camera_,profile.rendering))return reject("Preview unavailable: "+error);
    if(activeGles_||activeUltra_||previous!=viewport_.frame().revision)++displayRevision_;
    activeUltra_=false;activeGles_=false;renderBackend_=cpuLabel;return true;
}
}
