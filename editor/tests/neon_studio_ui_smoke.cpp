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
        ws.qualityAvailable=true;ws.editorCamera=OrbitCamera{};ws.cameraNavigationAvailable=true;
        auto initial=ws.document.entities();
        auto frame=[&](){
            auto profile=qualityProfile(ws.previewQuality,ws.previewExposure,ws.previewPost);
            CHECK(view.refresh(ws.document,320,240,err,ws.editorCamera,profile.rendering));
            const auto& f=view.frame();ws.viewportTexture=2;ws.viewportTextureSize={float(f.width),float(f.height)};ws.previewDiagnostics=view.diagnostics();
            ImGui::NewFrame();auto info=drawEditorWorkspace(ws);ImGui::Render();return info;
        };
        auto info=frame();info=frame();
        auto click=[&](WidgetBounds b){
            CHECK(b.max.x>b.min.x);io.AddMousePosEvent((b.min.x+b.max.x)*.5f,(b.min.y+b.max.y)*.5f);frame();
            io.AddMouseButtonEvent(0,true);frame();io.AddMouseButtonEvent(0,false);info=frame();info=frame();
        };
        click(info.neonStudio);click(info.neonCancel);CHECK(ws.document.entities()==initial);
        click(info.neonStudio);click(info.neonConfirm);CHECK(ws.document.entities().size()==16&&ws.previewPost.bloom&&ws.previewPost.fxaa&&view.diagnostics().postApplied);
        auto saved=ws.document.entities();auto pixels=view.frame().rgba;
        click(info.postButton);click(info.bloomToggle);CHECK(!ws.previewPost.bloom&&view.frame().rgba!=pixels&&ws.document.entities()==saved);
        click(info.fxaaToggle);CHECK(!ws.previewPost.fxaa&&ws.document.entities()==saved);
        std::cout<<"PASS actual Neon Studio Cancel/Load and post effects controls affecting live frame, no authored changes\n";
        ImGui::DestroyContext();return 0;
    }catch(const std::exception& e){std::cerr<<e.what()<<"\n";ImGui::DestroyContext();return 1;}
}
