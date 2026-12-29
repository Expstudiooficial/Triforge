#include "triforge/editor_workspace.hpp"
#include <imgui.h>
#include <cstdio>
#include <iostream>
#include <stdexcept>
using namespace triforge::editor;
#define CHECK(x) do{if(!(x))throw std::runtime_error(std::string("failed: ")+#x);}while(false)
int main(int argc,char** argv){
    ImGui::CreateContext();
    try{
        CHECK(argc==2);auto& io=ImGui::GetIO();io.DisplaySize={1280,800};io.DeltaTime=1.f/60;io.IniFilename=nullptr;
        unsigned char* atlas=nullptr;int aw=0,ah=0;io.Fonts->GetTexDataAsRGBA32(&atlas,&aw,&ah);io.Fonts->SetTexID(1);
        CHECK(atlas!=nullptr);applyEditorTheme();Workspace ws;PluginHost host(ws.document);std::string error;
        const auto initial=ws.document.entities();
        auto sync=[&](){ws.activePlugins=host.plugins();ws.pluginCommands=host.commands();ws.pluginRenderers=host.previewRenderers();};
        ws.inspectPluginAction=[&](const std::string& path){ws.pluginCandidate=inspectPlugin(path,error);CHECK(ws.pluginCandidate);};
        ws.loadPluginAction=[&](){CHECK(ws.pluginCandidate);CHECK(host.load(*ws.pluginCandidate,true,error));ws.pluginCandidate.reset();sync();};
        ws.unloadPluginAction=[&](){CHECK(host.unloadLast(error));sync();};
        ws.invokePluginAction=[&](const std::string& id){CHECK(host.invoke(id,error));sync();};
        std::snprintf(ws.pluginPath.data(),ws.pluginPath.size(),"%s",argv[1]);
        auto frame=[&](){ImGui::NewFrame();auto info=drawEditorWorkspace(ws);ImGui::Render();return info;};
        auto info=frame();info=frame();
        auto click=[&](WidgetBounds b){
            CHECK(b.max.x>b.min.x);io.AddMousePosEvent((b.min.x+b.max.x)*.5f,(b.min.y+b.max.y)*.5f);frame();
            io.AddMouseButtonEvent(0,true);frame();io.AddMouseButtonEvent(0,false);info=frame();info=frame();
        };
        click(info.pluginButton);click(info.inspectPluginButton);CHECK(ws.pluginCandidate&&host.plugins().empty());
        click(info.cancelPluginButton);CHECK(!ws.pluginCandidate&&host.plugins().empty());
        click(info.inspectPluginButton);click(info.trustPluginButton);CHECK(ws.activePlugins.size()==1&&ws.pluginCommands.size()==1);
        CHECK(info.pluginRendererButtons.size()==1);click(info.pluginRendererButtons[0]);CHECK(ws.selectedPluginRenderer=="triforge.example/preview-renderer");
        CHECK(host.renderPreview(ws.selectedPluginRenderer,ws.document,320,240,OrbitCamera{},PreviewRenderOptions{},error));
        click(info.builtinRendererButton);CHECK(ws.selectedPluginRenderer.empty());
        CHECK(info.pluginCommandButtons.size()==1);click(info.pluginCommandButtons[0]);
        CHECK(ws.document.entities().size()==initial.size()+1);
        click(info.unloadPluginButton);CHECK(ws.activePlugins.empty()&&ws.pluginCommands.empty());
        click(info.closePluginButton);click(info.undo);CHECK(ws.document.entities()==initial);
        std::cout<<"PASS actual Plugins manager: inspect/cancel/trust, renderer select/restore, native command creates cube, unload, normal Undo restores scene\n";
        ImGui::DestroyContext();return 0;
    }catch(const std::exception& e){std::cerr<<e.what()<<"\n";ImGui::DestroyContext();return 1;}
}
