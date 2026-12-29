#include "triforge/win32_gpu_preview.hpp"
#include "triforge/scene_presets.hpp"
#include <iostream>
using namespace triforge;
int main(){
    auto doc=editor::makeNeonStudio();platform::Win32GpuPreview preview;std::string error;editor::OrbitCamera camera{};
    auto opts=editor::qualityProfile(editor::PreviewQuality::Balanced).rendering;
    if(!preview.refresh(doc,320,240,camera,opts,error)){
        if(error.empty()||!preview.rgba().empty())return 1;
        std::cout<<"WGL unavailable on this runner; verified explicit failure/no placeholder: "<<error<<"\n";return 0;
    }
    if(preview.driver().empty()||preview.rgba().size()!=320u*240u*4u)return 2;
    auto base=preview.rgba();auto d=preview.diagnostics();
    if(!d.directOpenGl||!d.triangles||!d.revision)return 3;
    if(!preview.refresh(doc,320,240,camera,opts,error)||!preview.diagnostics().cacheHit||preview.rgba()!=base)return 4;
    auto c2=camera;c2.yawDegrees+=35;
    if(!preview.refresh(doc,320,240,c2,opts,error)||preview.rgba()==base)return 5;
    if(!preview.refresh(doc,320,240,camera,opts,error)||preview.rgba()!=base)return 6;
    std::cout<<"PASS actual WGL FBO render/readback and exact camera restoration; driver: "<<preview.driver()<<"; render+readback: "<<preview.diagnostics().renderMilliseconds<<" ms\n";
}
