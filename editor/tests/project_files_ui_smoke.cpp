#include "triforge/editor_workspace.hpp"
#include <chrono>
#include <filesystem>
#include <cstdio>
#include <iostream>
#include <stdexcept>
using namespace triforge::editor;
namespace fs=std::filesystem;
#define CHECK(x) do{if(!(x))throw std::runtime_error(std::string("failed: ")+#x);}while(false)
int main(){
    auto path=fs::temp_directory_path()/("triforge-ui-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count())+".tfedit");
    ImGui::CreateContext();
    try{
        auto& io=ImGui::GetIO();io.DisplaySize={1280,800};io.DeltaTime=1.f/60;io.IniFilename=nullptr;
        unsigned char* atlas=nullptr;int aw=0,ah=0;io.Fonts->GetTexDataAsRGBA32(&atlas,&aw,&ah);io.Fonts->SetTexID(1);
        CHECK(atlas!=nullptr);applyEditorTheme();Workspace ws;std::snprintf(ws.projectPath.data(),ws.projectPath.size(),"%s",path.string().c_str());
        auto frame=[&](){ImGui::NewFrame();auto info=drawEditorWorkspace(ws);ImGui::Render();return info;};
        auto info=frame();info=frame();auto count=ws.document.entities().size();
        auto click=[&](WidgetBounds b){
            CHECK(b.max.x>b.min.x);io.AddMousePosEvent((b.min.x+b.max.x)*.5f,(b.min.y+b.max.y)*.5f);frame();
            io.AddMouseButtonEvent(0,true);frame();io.AddMouseButtonEvent(0,false);info=frame();info=frame();
        };
        CHECK(!ws.unsaved());click(info.saveProject);CHECK(fs::exists(path)&&!ws.unsaved());
        click(info.addCube);CHECK(ws.unsaved()&&ws.document.entities().size()==count+1);
        click(info.loadProject);CHECK(ws.unsaved());click(info.loadCancel);CHECK(ws.unsaved()&&ws.document.entities().size()==count+1);
        click(info.loadProject);click(info.loadConfirm);CHECK(!ws.unsaved()&&ws.document.entities().size()==count);
        CHECK(ws.inspectorDraft);ws.inspectorDraft->name="Unapplied";info=frame();CHECK(ws.unsaved());
        click(info.saveProject);CHECK(ws.status=="Apply or reset inspector draft before saving");
        click(info.loadProject);click(info.loadConfirm);CHECK(!ws.unsaved()&&ws.document.entities().size()==count);
        std::cout<<"PASS actual pointer save, dirty marker, cancel/confirm destructive load, unapplied draft protection\n";
        ImGui::DestroyContext();fs::remove(path);return 0;
    }catch(const std::exception& e){std::cerr<<e.what()<<"\n";ImGui::DestroyContext();fs::remove(path);return 1;}
}
