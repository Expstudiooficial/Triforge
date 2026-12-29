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
        CHECK(view.refresh(ws.document,640,480,err));const auto& data=view.frame();
        ws.viewportTexture=2;ws.viewportTextureSize={640,480};ws.viewportLabel="CPU preview";
        const auto revision=data.revision;
        ws.viewportPick=[&](double u,double v){return view.pick(u,v,revision);};
        auto frame=[&](){ImGui::NewFrame();auto info=drawEditorWorkspace(ws);ImGui::Render();return info;};
        auto info=frame();info=frame();CHECK(info.viewportImage.max.x>info.viewportImage.min.x);
        auto click=[&](double u,double v){
            auto b=info.viewportImage;
            io.AddMousePosEvent(static_cast<float>(b.min.x+(b.max.x-b.min.x)*u),static_cast<float>(b.min.y+(b.max.y-b.min.y)*v));frame();
            io.AddMouseButtonEvent(0,true);frame();io.AddMouseButtonEvent(0,false);info=frame();
        };
        ws.document.select(1);info=frame();
        std::size_t n=0;double sx=0,sy=0;
        for(int y=20;y<data.height-20;y++)for(int x=20;x<data.width-20;x++){
            auto i=static_cast<std::size_t>(y*data.width+x)*4;
            if(data.rgba[i]>data.rgba[i+1]+20&&data.rgba[i]>data.rgba[i+2]+20){sx+=x+.5;sy+=y+.5;++n;}
        }
        bool found=n>0;CHECK(found);double u=sx/n/data.width,v=sy/n/data.height;
        CHECK(view.pick(u,v,revision).entity==3);
        click(u,v);
        std::cout<<"Selection after click: "<<ws.document.selection().value_or(0)<<" status "<<ws.status<<" pick "<<u<<","<<v<<"\n";
        CHECK(found&&ws.document.selection()==3);click(.03,.03);CHECK(!ws.document.selection());
        ws.document.select(3);ws.viewportPick=[](double,double){return ViewportHit{};};info=frame();click(.03,.03);CHECK(ws.document.selection()==3);
        std::cout<<"PASS actual viewport image clicks select runtime cube, clear on sky, preserve selection on invalid frame\n";
        ImGui::DestroyContext();return 0;
    }catch(const std::exception& e){std::cerr<<e.what()<<"\n";ImGui::DestroyContext();return 1;}
}
