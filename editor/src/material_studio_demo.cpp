#include "triforge/scene_presets.hpp"
#include "triforge/runtime_export.hpp"
#include "triforge/software_viewport.hpp"
#include <fstream>
#include <iostream>
using namespace triforge::editor;
int main(int argc,char** argv){
    if(argc!=3){std::cerr<<"Usage: material_studio_demo <scene.tfscene.json> <render.ppm>\n";return 2;}
    auto doc=makeMaterialStudio();std::string error;
    std::ofstream json(argv[1]);if(!json||!exportRuntimeScene(doc,"TriForge Material Studio",json,error)){std::cerr<<error<<"\n";return 1;}
    SoftwareViewport view;if(!view.refresh(doc,960,640,error)){std::cerr<<error<<"\n";return 1;}
    const auto& frame=view.frame();std::ofstream out(argv[2],std::ios::binary);
    out<<"P6\n"<<frame.width<<" "<<frame.height<<"\n255\n";
    for(std::size_t i=0;i<frame.rgba.size();i+=4)out.write(reinterpret_cast<const char*>(frame.rgba.data()+i),3);
    std::cout<<"Material studio: "<<frame.entityCount<<" entities, "<<frame.lightCount<<" lights, "<<frame.triangles<<" drawn triangles, "<<frame.milliseconds<<" ms CPU render\n";
    if(!frame.warnings.empty()||!out)return 1;
    return 0;
}
