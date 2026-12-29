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
        CHECK(atlas!=nullptr);applyEditorTheme();Workspace ws;
        auto frame=[&](){ImGui::NewFrame();auto info=drawEditorWorkspace(ws);ImGui::Render();return info;};
        auto info=frame();info=frame();const auto size=ws.document.entities().size();
        auto click=[&](WidgetBounds b){
            CHECK(b.max.x>b.min.x);io.AddMousePosEvent((b.min.x+b.max.x)*.5f,(b.min.y+b.max.y)*.5f);frame();
            io.AddMouseButtonEvent(0,true);frame();io.AddMouseButtonEvent(0,false);info=frame();info=frame();
        };
        click(info.materialStudio);CHECK(ws.document.entities().size()==size);click(info.loadDemoCancel);CHECK(ws.document.entities().size()==size);
        click(info.materialStudio);click(info.loadDemoConfirm);CHECK(ws.document.entities().size()==15);
        CHECK(!ws.document.canUndo()&&ws.document.selection()&&ws.document.find(*ws.document.selection())->name=="Glazed cobalt");
        std::cout<<"PASS actual UI Material Studio popup: Cancel preserves existing scene, Confirm loads 15-entity clean editable preset\n";
        ImGui::DestroyContext();return 0;
    }catch(const std::exception& e){std::cerr<<e.what()<<"\n";ImGui::DestroyContext();return 1;}
}
