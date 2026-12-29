#include "triforge/editor_workspace.hpp"
#include "triforge/software_viewport.hpp"
#include <imgui.h>
#include <iostream>
#include <stdexcept>
using namespace triforge::editor;
#define CHECK(x) do{if(!(x))throw std::runtime_error(std::string("failed: ")+#x);}while(false)
int main(){
    ImGui::CreateContext();
    try{
        auto& io=ImGui::GetIO();io.DisplaySize={1280,800};io.DeltaTime=1.f/60;io.IniFilename=nullptr;
        unsigned char* atlas=nullptr;int aw=0,ah=0;io.Fonts->GetTexDataAsRGBA32(&atlas,&aw,&ah);io.Fonts->SetTexID(1);
        CHECK(atlas!=nullptr);applyEditorTheme();Workspace ws;SoftwareViewport view;std::string err;
        ws.qualityAvailable=true;
#ifdef TRIFORGE_HAS_ULTRA
        ws.ultraAvailable=true;
#endif
        ws.editorCamera=OrbitCamera{};ws.cameraNavigationAvailable=true;
        const auto initial=ws.document.entities();
        auto frame=[&](){
            auto profile=qualityProfile(ws.previewQuality,ws.previewExposure);
            CHECK(view.refresh(ws.document,profile.width,profile.height,err,ws.editorCamera,profile.rendering));
            const auto& f=view.frame();ws.viewportTexture=2;ws.viewportTextureSize={float(f.width),float(f.height)};
            ws.previewDiagnostics=view.diagnostics();
            ImGui::NewFrame();auto info=drawEditorWorkspace(ws);ImGui::Render();return info;
        };
        auto info=frame();info=frame();CHECK(ws.previewDiagnostics->width==640&&ws.previewDiagnostics->cacheHit);
        auto click=[&](WidgetBounds b){
            CHECK(b.max.x>b.min.x);io.AddMousePosEvent((b.min.x+b.max.x)*.5f,(b.min.y+b.max.y)*.5f);frame();
            io.AddMouseButtonEvent(0,true);frame();io.AddMouseButtonEvent(0,false);info=frame();info=frame();
        };
        click(info.qualityPicker);CHECK(info.qualityOptions.size()==(ws.ultraAvailable?4:3));click(info.qualityOptions[0]);
        CHECK(ws.previewQuality==PreviewQuality::Draft&&ws.previewDiagnostics->width==320&&!ws.previewDiagnostics->shadowsRendered);
        click(info.qualityPicker);click(info.qualityOptions[2]);CHECK(ws.previewQuality==PreviewQuality::High&&ws.previewDiagnostics->width==960&&ws.previewDiagnostics->shadowsRendered);
        #ifdef TRIFORGE_HAS_ULTRA
        click(info.qualityPicker);click(info.qualityOptions[3]);CHECK(ws.previewQuality==PreviewQuality::Ultra&&ws.previewDiagnostics->ultraScale==2);
#endif
        const auto before=ws.previewExposure;
        auto slider=info.exposureSlider;float x=slider.min.x+75,y=(slider.min.y+slider.max.y)*.5f;
        io.AddMousePosEvent(x,y);frame();io.AddMouseButtonEvent(0,true);frame();io.AddMouseButtonEvent(0,false);info=frame();info=frame();
        CHECK(ws.previewExposure!=before);CHECK(ws.document.entities()==initial&&!ws.unsaved());
        std::cout<<"PASS actual preview quality dropdown Draft/High and exposure slider; real render metrics, unchanged scene\n";
        ImGui::DestroyContext();return 0;
    }catch(const std::exception& e){std::cerr<<e.what()<<"\n";ImGui::DestroyContext();return 1;}
}
