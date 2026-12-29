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
        CHECK(atlas!=nullptr);applyEditorTheme();Workspace ws;auto initial=ws.document.entities();
        auto frame=[&](){ImGui::NewFrame();auto info=drawEditorWorkspace(ws);ImGui::Render();return info;};
        auto info=frame();info=frame();
        auto click=[&](WidgetBounds b){
            CHECK(b.max.x>b.min.x);io.AddMousePosEvent((b.min.x+b.max.x)*.5f,(b.min.y+b.max.y)*.5f);frame();
            io.AddMouseButtonEvent(0,true);frame();io.AddMouseButtonEvent(0,false);info=frame();info=frame();
        };
        CHECK(ws.locale.current()=="en");click(info.languagePicker);CHECK(info.languageOptions.size()==2);
        click(info.languageOptions[1]);CHECK(ws.locale.current()=="sk"&&ws.document.entities()==initial);
        CHECK(std::string(ws.locale.text("Undo"))=="Späť");
        click(info.addCube);CHECK(ws.document.entities().size()==initial.size()+1);
        click(info.undo);CHECK(ws.document.entities()==initial);
        click(info.materialStudio);click(info.loadDemoCancel);CHECK(ws.document.entities()==initial);
        click(info.languagePicker);CHECK(info.languageOptions.size()==2);click(info.languageOptions[0]);CHECK(ws.locale.current()=="en");
        CHECK(ws.document.entities()==initial);
        std::cout<<"PASS actual language dropdown English -> Slovak -> English, localized create/undo and modal Cancel; project unchanged by switching\n";
        ImGui::DestroyContext();return 0;
    }catch(const std::exception& e){std::cerr<<e.what()<<"\n";ImGui::DestroyContext();return 1;}
}
