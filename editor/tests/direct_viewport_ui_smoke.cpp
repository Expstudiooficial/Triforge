#include "triforge/editor_workspace.hpp"
#include <imgui.h>
#include <iostream>
#include <limits>
#include <stdexcept>
using namespace triforge::editor;
#define CHECK(x) do{if(!(x))throw std::runtime_error(std::string("failed: ")+#x);}while(false)
int main(){
    ImGui::CreateContext();
    try{
        auto& io=ImGui::GetIO();io.DisplaySize={1280,800};io.DeltaTime=1.f/60;io.IniFilename=nullptr;
        unsigned char* atlas=nullptr;int aw=0,ah=0;io.Fonts->GetTexDataAsRGBA32(&atlas,&aw,&ah);io.Fonts->SetTexID(1);
        CHECK(atlas!=nullptr);applyEditorTheme();Workspace ws;ws.cameraNavigationAvailable=true;ws.directAvailable=true;
        ws.viewportTexture=2;ws.viewportTextureSize={640,480};auto initial=ws.document.entities();
        auto frame=[&](){ws.viewportFlipY=ws.directEnabled;ImGui::NewFrame();auto info=drawEditorWorkspace(ws);ImGui::Render();return info;};
        auto info=frame();info=frame();
        auto topUv=[&](){
            const ImDrawData* data=ImGui::GetDrawData();float top=std::numeric_limits<float>::max(),uv=-1;
            for(int i=0;i<data->CmdListsCount;++i){
                auto* list=data->CmdLists[i];
                for(const auto& cmd:list->CmdBuffer)if(cmd.GetTexID()==2){
                    for(unsigned k=0;k<cmd.ElemCount;++k){
                        const auto& v=list->VtxBuffer[list->IdxBuffer[cmd.IdxOffset+k]+cmd.VtxOffset];
                        if(v.pos.y<top){top=v.pos.y;uv=v.uv.y;}
                    }
                }
            }return uv;
        };
        CHECK(topUv()==0);
        auto click=[&](WidgetBounds b){
            CHECK(b.max.x>b.min.x);io.AddMousePosEvent((b.min.x+b.max.x)*.5f,(b.min.y+b.max.y)*.5f);frame();
            io.AddMouseButtonEvent(0,true);frame();io.AddMouseButtonEvent(0,false);info=frame();info=frame();
        };
        click(info.directToggle);CHECK(ws.directEnabled&&topUv()==1);
        click(info.directToggle);CHECK(!ws.directEnabled&&topUv()==0&&ws.document.entities()==initial);
        std::cout<<"PASS actual direct OpenGL toggle and ImGui top-row UV flip/restoration, unchanged project\n";
        ImGui::DestroyContext();return 0;
    }catch(const std::exception& e){std::cerr<<e.what()<<"\n";ImGui::DestroyContext();return 1;}
}
