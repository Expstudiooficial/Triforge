#include "triforge/editor_workspace.hpp"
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
        CHECK(atlas!=nullptr);applyEditorTheme();Workspace ws;auto initial=ws.document.entities();int checked=0;
        ws.checkUpdates=[&](){++checked;ws.updateResult={UpdateState::Available,"0.2.0","Test release",{},UpdateArtifact{"msix","https://example.invalid/Test.msix",std::string(64,'0'),0}};ws.updatePrompt=true;};
        auto frame=[&](){ImGui::NewFrame();auto info=drawEditorWorkspace(ws);ImGui::Render();return info;};
        auto info=frame();info=frame();
        auto click=[&](WidgetBounds b){
            CHECK(b.max.x>b.min.x);io.AddMousePosEvent((b.min.x+b.max.x)*.5f,(b.min.y+b.max.y)*.5f);frame();
            io.AddMouseButtonEvent(0,true);frame();io.AddMouseButtonEvent(0,false);info=frame();info=frame();
        };
        click(info.updatesButton);click(info.checkUpdateButton);CHECK(checked==1&&ws.updateResult.state==UpdateState::Available);
        CHECK(info.installUpdateButton.max.x>info.installUpdateButton.min.x);
        click(info.installUpdateButton);CHECK(checked==1&&ws.document.entities()==initial);
        click(info.dismissUpdateButton);CHECK(!ws.unsaved()&&ws.document.entities()==initial);
        std::cout<<"PASS real Updates dialog/check/available manifest/disabled unsigned installation and dismiss; document unchanged\n";
        ImGui::DestroyContext();return 0;
    }catch(const std::exception& e){std::cerr<<e.what()<<"\n";ImGui::DestroyContext();return 1;}
}
