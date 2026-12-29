#include "triforge/scene_presets.hpp"
#include "triforge/software_viewport.hpp"
#include "triforge/runtime_export.hpp"
#include "engine/SceneLoader.h"
#include <iostream>
#include <sstream>
#include <fstream>
#include <stdexcept>
using namespace triforge::editor;
#define CHECK(x) do{if(!(x))throw std::runtime_error(std::string("failed: ")+#x);}while(false)
void ppm(const PreviewFrame& frame,const char* path){
    std::ofstream out(path,std::ios::binary);out<<"P6\n"<<frame.width<<" "<<frame.height<<"\n255\n";
    for(size_t i=0;i<frame.rgba.size();i+=4)out.write(reinterpret_cast<const char*>(frame.rgba.data()+i),3);CHECK(out);
}
int main(int argc,char** argv){
    try{
        auto doc=makeNeonStudio();CHECK(doc.entities().size()==16&&doc.selection());
        const auto id=*doc.selection();CHECK(hasEmissive(*doc.find(id)->components.material));
        std::stringstream project;CHECK(doc.save(project)&&project.str().starts_with("TFSCENE 4\n"));
        Document reopened;std::string error;CHECK(reopened.load(project,error)&&reopened.entities()==doc.entities());
        std::ostringstream json;CHECK(exportRuntimeScene(reopened,"Neon Studio",json,error)&&json.str().find("\"version\":2")!=std::string::npos);
        auto loaded=engine::loadSceneJson(json.str());CHECK(loaded.ok&&loaded.warnings.empty()&&loaded.entityCount==16);
        auto* m=loaded.scene.registry().get<engine::MeshRenderer>(loaded.idMap.at(id));CHECK(m&&m->emissiveIntensity>4&&m->emissive.x>.9);
        if(argc>=2){std::ofstream sample(argv[1]);sample<<json.str();CHECK(sample);}
        SoftwareViewport view;PreviewRenderOptions off;PostEffects effects;effects.bloom=true;
        auto on=off;on.post=effects;
        CHECK(view.refresh(reopened,640,480,error,{},off));auto direct=view.frame().rgba;auto rev=view.frame().revision;
        CHECK(!view.diagnostics().postApplied);if(argc>=3)ppm(view.frame(),argv[2]);
        CHECK(view.refresh(reopened,640,480,error,{},on));auto bloom=view.frame().rgba;CHECK(view.diagnostics().postApplied&&view.diagnostics().hdrTarget&&view.frame().revision>rev);
        size_t changed=0,brightened=0;
        for(size_t i=0;i<direct.size();i+=4){
            if(direct[i]!=bloom[i]||direct[i+1]!=bloom[i+1]||direct[i+2]!=bloom[i+2])++changed;
            if(int(bloom[i])+bloom[i+1]+bloom[i+2]>int(direct[i])+direct[i+1]+direct[i+2]+4)++brightened;
        }
        CHECK(changed>100&&brightened>100);
        on.post.fxaa=true;on.post.vignette=.25f;CHECK(view.refresh(reopened,640,480,error,{},on)&&view.frame().rgba!=bloom);
        if(argc>=4)ppm(view.frame(),argv[3]);
        auto stable=view.frame().revision;CHECK(view.refresh(reopened,640,480,error,{},on)&&view.diagnostics().cacheHit&&view.frame().revision==stable);
        CHECK(view.refresh(reopened,640,480,error,{},off)&&view.frame().rgba==direct);
        auto disabled=reopened.find(id)->components;disabled.material->emissiveIntensity=0;CHECK(reopened.setComponents(id,disabled));
        CHECK(view.refresh(reopened,640,480,error,{},off)&&view.frame().rgba!=direct);
        CHECK(reopened.undo()&&view.refresh(reopened,640,480,error,{},off)&&view.frame().rgba==direct);
        auto bad=disabled;bad.material->emissive[0]=-1;CHECK(!reopened.setComponents(id,bad));
        CHECK(reopened.entities()==doc.entities());
        std::cout<<"PASS actual v0.9 HDR bloom "<<changed<<" changed pixels / "<<brightened<<" brightened pixels, FXAA/vignette, cache, v4/v2 roundtrip, emissive undo exact\n";return 0;
    }catch(const std::exception& e){std::cerr<<e.what()<<"\n";return 1;}
}
