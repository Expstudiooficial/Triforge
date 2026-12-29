#include "triforge/editor_workspace.hpp"
#include <imgui.h>
#include <iostream>
#include <fstream>
#include <cstdio>
#include <iterator>
#include <stdexcept>
using namespace triforge::editor;
#define CHECK(x) do{if(!(x))throw std::runtime_error(std::string("failed: ")+#x);}while(false)

int main(int argc,char** argv){
    ImGui::CreateContext();
    try {
        auto& io=ImGui::GetIO();io.DisplaySize={1280,800};io.DeltaTime=1.0f/60;io.IniFilename=nullptr;
        unsigned char* pixels=nullptr;int w=0,h=0;io.Fonts->GetTexDataAsRGBA32(&pixels,&w,&h);io.Fonts->SetTexID(1);
        CHECK(pixels&&w>0&&h>0);applyEditorTheme();
        Workspace ws;
        auto frame=[&](){ImGui::NewFrame();auto info=drawEditorWorkspace(ws);ImGui::Render();return info;};
        auto info=frame();info=frame();
        CHECK(ImGui::GetDrawData()->TotalVtxCount>1000);
        const auto original=ws.document.entities().size();
        auto click=[&](WidgetBounds b){
            auto center=ImVec2((b.min.x+b.max.x)/2,(b.min.y+b.max.y)/2);
            io.AddMousePosEvent(center.x,center.y);frame();
            io.AddMouseButtonEvent(0,true);frame();
            io.AddMouseButtonEvent(0,false);return frame();
        };
        info=click(info.addCube);CHECK(ws.document.entities().size()==original+1);
        CHECK(ws.document.selection());CHECK(ws.document.find(*ws.document.selection())->components.mesh);
        info=click(info.undo);CHECK(ws.document.entities().size()==original);
        CHECK(ImGui::GetDrawData()->TotalVtxCount>1000);
        const auto selected=ws.document.selection();CHECK(selected);
        const auto before=ws.document.find(*selected)->transform;CHECK(ws.inspectorDraft.has_value());
        ws.inspectorDraft->name="Edited with Inspector";
        ws.inspectorDraft->transform.position[0]=4.25;
        info=frame();info=click(info.applyInspector);
        CHECK(ws.document.find(*selected)->name=="Edited with Inspector");
        CHECK(ws.document.find(*selected)->transform.position[0]==4.25);
        info=click(info.undo);CHECK(ws.document.find(*selected)->transform==before);
        if(argc==2){
            std::snprintf(ws.exportPath.data(),ws.exportPath.size(),"%s",argv[1]);info=frame();click(info.exportScene);
            std::ifstream saved(argv[1]);std::string json((std::istreambuf_iterator<char>(saved)),{});
            CHECK(json.find("triforge-scene")!=std::string::npos);CHECK(ws.status=="Runtime v1 scene exported");
        }
        std::cout<<"PASS native ImGui draw data and actual pointer clicks: create mesh, undo atomic creation, apply inspector properties, undo properties, optional actual export\n";
        ImGui::DestroyContext();return 0;
    } catch(const std::exception& e){std::cerr<<e.what()<<"\n";ImGui::DestroyContext();return 1;}
}
