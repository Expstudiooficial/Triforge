#include "triforge/direct_viewport.hpp"
#include <iostream>
#include <stdexcept>
using namespace triforge::editor;
#define CHECK(x) do{if(!(x))throw std::runtime_error(std::string("failed: ")+#x);}while(false)
int main(){
    try{
        Document doc;Components cube;cube.mesh=Mesh{MeshKind::Cube,{}};cube.material=Material{};
        Transform t;t.position={0,.5,0};auto id=doc.create("Cube",{},t,cube);CHECK(id);
        Components sun;sun.light=Light{};CHECK(doc.create("Sun",{}, {},sun));
        DirectViewport direct;OrbitCamera camera;PreviewRenderOptions options;options.post.bloom=true;
        unsigned calls=0;uint64_t meshUid=0;engine::Entity usedCamera=0;bool fail=false;
        auto backend=[&](const engine::Scene& scene,engine::Entity c,int w,int h,const engine::RenderSettings& settings){
            ++calls;CHECK(settings.bloom);CHECK(scene.registry().get<engine::Camera>(c));
            CHECK(scene.meshCount()==1&&scene.mesh(0));auto uid=scene.mesh(0)->uid;
            if(meshUid)CHECK(uid==meshUid);meshUid=uid;usedCamera=c;
            engine::HostTexture out;out.ok=!fail;out.textureId=123;out.width=w;out.height=h;out.flipY=true;out.generation=calls;
            // Software renderer is an intentional headless test double for the
            // texture callback. This is NOT a native OpenGL-context test.
            engine::SoftwareRenderer cpu;auto image=cpu.render(scene,c,w,h,&out.stats,settings);
            CHECK(image.width==w&&image.height==h&&out.stats.entitiesDrawn>0);return out;
        };
        std::string err;CHECK(direct.refresh(doc,320,240,camera,options,backend,err));CHECK(calls==1&&direct.sceneBuilds()==1&&direct.cachedMeshIdentities()==1);
        CHECK(direct.texture().ok&&direct.texture().flipY&&direct.diagnostics().directOpenGl);
        auto revision=direct.diagnostics().revision;auto g=direct.gizmo(*id,revision);CHECK(g&&direct.pick(g->pivot.u,g->pivot.v,revision).entity==id);
        CHECK(direct.refresh(doc,320,240,camera,options,backend,err)&&calls==1&&direct.diagnostics().cacheHit);
        auto oldCamera=usedCamera;CHECK(camera.orbit(35,12));CHECK(direct.refresh(doc,320,240,camera,options,backend,err));
        CHECK(calls==2&&direct.sceneBuilds()==1&&usedCamera==oldCamera&&!direct.pick(.5,.5,revision).valid);
        t.position[0]=.5;CHECK(doc.setTransform(*id,t));
        CHECK(direct.refresh(doc,320,240,camera,options,backend,err)&&calls==3&&direct.sceneBuilds()==2&&direct.cachedMeshIdentities()==1);
        revision=direct.diagnostics().revision;auto pivot=direct.worldPivot(*id,revision);CHECK(pivot&&(*pivot)[0]==.5);
        CHECK(doc.undo());CHECK(direct.refresh(doc,320,240,camera,options,backend,err)&&calls==4&&direct.cachedMeshIdentities()==1);
        CHECK(direct.refresh(doc,640,480,camera,options,backend,err)&&calls==5&&direct.sceneBuilds()==3);
        revision=direct.diagnostics().revision;fail=true;CHECK(camera.zoom(1));
        CHECK(!direct.refresh(doc,640,480,camera,options,backend,err)&&!direct.texture().ok&&!direct.pick(.5,.5,revision).valid);
        fail=false;CHECK(direct.refresh(doc,640,480,camera,options,backend,err)&&direct.texture().ok);
        CHECK(!direct.refresh(doc,640,480,{},options,backend,err)); // no authored game camera
        std::cout<<"PASS headless callback contract: real scene and post settings, mesh UID reused across document edits, camera-only no reload, cache, picking, failed texture invalidation and retry\n";return 0;
    }catch(const std::exception& e){std::cerr<<e.what()<<"\n";return 1;}
}
