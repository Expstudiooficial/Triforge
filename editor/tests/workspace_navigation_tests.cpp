#include "triforge/editor_workspace.hpp"
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <iostream>
#include <stdexcept>
using namespace triforge::editor;
namespace fs=std::filesystem;
#define CHECK(x) do{if(!(x))throw std::runtime_error(std::string("failed: ")+#x);}while(false)

int main(){
    struct Context{Context(){ImGui::CreateContext();}~Context(){ImGui::DestroyContext();}} context;
    const auto path=fs::temp_directory_path()/("triforge-nav-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count())+".tfedit");
    const auto second=fs::path(path.string()+".second");
    const auto fresh=fs::path(path.string()+".new.tfedit");
    try{
        auto& io=ImGui::GetIO();io.DisplaySize={1280,800};io.DeltaTime=1.f/60;io.IniFilename=nullptr;
        unsigned char* atlas=nullptr;int aw=0,ah=0;
        io.Fonts->GetTexDataAsRGBA32(&atlas,&aw,&ah);io.Fonts->SetTexID(1);
        CHECK(atlas!=nullptr);applyEditorTheme();Workspace ws;ws.qualityAvailable=true;
        const auto initial=ws.document.entities();
        std::snprintf(ws.projectPath.data(),ws.projectPath.size(),"%s",path.string().c_str());
        int agentOpened=0;ws.openAgentPanel=[&](){++agentOpened;};
        WorkspaceFrameInfo info{};
        const auto frame=[&](){ImGui::NewFrame();info=drawEditorWorkspace(ws);ImGui::Render();};
        const auto click=[&](WidgetBounds b){
            CHECK(b.max.x>b.min.x&&b.max.y>b.min.y&&b.max.x<=io.DisplaySize.x&&b.max.y<=io.DisplaySize.y);
            io.AddMousePosEvent((b.min.x+b.max.x)*.5f,(b.min.y+b.max.y)*.5f);frame();
            io.AddMouseButtonEvent(0,true);frame();io.AddMouseButtonEvent(0,false);frame();frame();
        };
        frame();frame();CHECK(ws.page==WorkspacePage::Scene);
        click(info.homePage);CHECK(ws.page==WorkspacePage::Home);
        click(info.saveProject);CHECK(fs::exists(path)&&ws.recentProjects.size()==1&&!ws.unsaved());
        std::snprintf(ws.projectPath.data(),ws.projectPath.size(),"%s",second.string().c_str());frame();
        click(info.saveProject);CHECK(fs::exists(second)&&ws.recentProjects.size()==2);
        click(info.assetsPage);CHECK(ws.page==WorkspacePage::Assets);
        click(info.addCube);CHECK(ws.document.entities().size()==initial.size()+1&&ws.unsaved());
        click(info.homePage);CHECK(info.recentProjectButtons.size()==2);
        click(info.recentProjectButtons[1]);click(info.loadCancel);CHECK(ws.document.entities().size()==initial.size()+1&&std::string(ws.projectPath.data())==second.string());
        click(info.recentProjectButtons[1]);click(info.loadConfirm);CHECK(ws.document.entities()==initial&&!ws.unsaved()&&std::string(ws.projectPath.data())==path.string());
        click(info.agentPanelButton);CHECK(agentOpened==1);
        click(info.settingsPage);CHECK(ws.page==WorkspacePage::Settings);
        ws.previewQuality=PreviewQuality::High;ws.previewExposure=1.6f;ws.showMoveGizmo=false;ws.snapTransforms=true;
        frame();click(info.resetViewportSettings);CHECK(ws.previewQuality==PreviewQuality::Balanced&&ws.previewExposure==.85f&&ws.showMoveGizmo&&!ws.snapTransforms);
        click(info.scenePage);CHECK(ws.page==WorkspacePage::Scene);
        click(info.addCube);CHECK(ws.document.entities().size()==initial.size()+1);click(info.undo);CHECK(ws.document.entities()==initial);
        // Desktop minimum-size layout: actual toolbar buttons still in-bounds in compact English.
        io.DisplaySize={900,650};frame();frame();
        CHECK(info.addCube.max.x<=900&&info.undo.max.x<=900&&info.assetsPage.max.x<=900);
        click(info.addCube);CHECK(ws.document.entities().size()==initial.size()+1);click(info.undo);CHECK(ws.document.entities()==initial);
        click(info.homePage);click(info.newProjectButton);
        std::snprintf(ws.newProjectPath.data(),ws.newProjectPath.size(),"%s",fresh.string().c_str());frame();
        click(info.newProjectConfirm);CHECK(ws.page==WorkspacePage::Scene&&fs::exists(fresh)&&!ws.unsaved()&&std::string(ws.projectPath.data())==fresh.string());
        fs::remove(fresh);fs::remove(path);fs::remove(second);std::cout<<"PASS real Home path save/recent restore with confirmation; Assets creation, AI callback, Settings reset, Scene create/undo and 900x650 layout\n";return 0;
    }catch(const std::exception& e){std::cerr<<e.what()<<"\n";fs::remove(fresh);fs::remove(path);fs::remove(second);return 1;}
}
