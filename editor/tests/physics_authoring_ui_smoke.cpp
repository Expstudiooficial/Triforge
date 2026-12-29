#include "triforge/editor_workspace.hpp"
#include "triforge/runtime_export.hpp"
#include "engine/SceneLoader.h"
#include <imgui.h>
#include <iostream>
#include <sstream>
#include <stdexcept>
using namespace triforge::editor;
#define CHECK(x) do{if(!(x))throw std::runtime_error(std::string("failed: ")+#x);}while(false)
int main(){
    ImGui::CreateContext();
    try{
        auto& io=ImGui::GetIO();io.DisplaySize={1280,800};io.DeltaTime=1.f/60;io.IniFilename=nullptr;
        unsigned char* atlas=nullptr;int aw=0,ah=0;io.Fonts->GetTexDataAsRGBA32(&atlas,&aw,&ah);io.Fonts->SetTexID(1);
        CHECK(atlas!=nullptr);applyEditorTheme();Workspace ws;const auto before=ws.document.entities();
        auto frame=[&](){ImGui::NewFrame();auto info=drawEditorWorkspace(ws);ImGui::Render();return info;};
        auto info=frame();info=frame();CHECK(ws.document.selection()==3&&!ws.document.find(3)->components.physics);
        auto click=[&](WidgetBounds b){
            CHECK(b.max.x>b.min.x);io.AddMousePosEvent((b.min.x+b.max.x)*.5f,(b.min.y+b.max.y)*.5f);frame();
            io.AddMouseButtonEvent(0,true);frame();io.AddMouseButtonEvent(0,false);info=frame();info=frame();
        };
        click(info.physicsToggle);CHECK(ws.inspectorDraft->components.physics&&!ws.document.find(3)->components.physics);
        click(info.applyInspector);CHECK(ws.document.find(3)->components.physics&&ws.document.find(3)->components.physics->body==BodyKind::Dynamic);
        std::ostringstream scene;std::string error;CHECK(exportRuntimeScene(ws.document,"UI physics",scene,error));
        auto loaded=engine::loadSceneJson(scene.str());CHECK(loaded.ok&&loaded.physicsBodyCount==1);
        click(info.undo);CHECK(ws.document.entities()==before);
        std::cout<<"PASS actual inspector physics toggle/apply/undo and actual runtime v2 loader\n";
        ImGui::DestroyContext();return 0;
    }catch(const std::exception& e){std::cerr<<e.what()<<"\n";ImGui::DestroyContext();return 1;}
}
