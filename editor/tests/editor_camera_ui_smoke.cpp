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
        ws.cameraNavigationAvailable=true;ws.editorCamera=OrbitCamera{};
        const auto initial=ws.document.entities();
        auto frame=[&](){
            CHECK(view.refresh(ws.document,320,240,err,ws.editorCamera));auto revision=view.frame().revision;
            ws.viewportTexture=2;ws.viewportTextureSize={320,240};
            ws.viewportPick=[&,revision](double u,double v){return view.pick(u,v,revision);};
            ws.viewportGizmo=[&,revision](EntityId id){return view.translationGizmo(id,revision);};
            ws.viewportFocus=[&,revision](EntityId id){return view.worldPivot(id,revision);};
            ImGui::NewFrame();auto info=drawEditorWorkspace(ws);ImGui::Render();return info;
        };
        auto info=frame();info=frame();auto original=view.frame().rgba;
        auto click=[&](WidgetBounds b){
            CHECK(b.max.x>b.min.x);io.AddMousePosEvent((b.min.x+b.max.x)*.5f,(b.min.y+b.max.y)*.5f);frame();
            io.AddMouseButtonEvent(0,true);frame();io.AddMouseButtonEvent(0,false);info=frame();info=frame();
        };
        auto drag=[&](int button,float dx,float dy){
            auto a=info.viewportImage;float x=a.min.x+(a.max.x-a.min.x)*.5f,y=a.min.y+(a.max.y-a.min.y)*.5f;
            io.AddMousePosEvent(x,y);frame();io.AddMouseButtonEvent(button,true);frame();CHECK(ws.cameraDragButton==button);
            io.AddMousePosEvent(x+dx,y+dy);frame();io.AddMouseButtonEvent(button,false);info=frame();info=frame();CHECK(ws.cameraDragButton==-1);
        };
        auto camera=ws.editorCamera;drag(ImGuiMouseButton_Right,50,20);
        CHECK(ws.editorCamera!=camera&&view.frame().rgba!=original);
        auto afterOrbit=ws.editorCamera;drag(ImGuiMouseButton_Middle,40,25);CHECK(ws.editorCamera->target!=afterOrbit->target);
        auto distance=ws.editorCamera->distance;
        io.AddMouseWheelEvent(0,1);info=frame();info=frame();CHECK(ws.editorCamera->distance<distance);
        click(info.focusCamera);CHECK(ws.editorCamera->target==ws.document.find(3)->transform.position);
        click(info.resetCamera);CHECK(ws.editorCamera==OrbitCamera{}&&view.frame().rgba==original);
        click(info.cameraMode);CHECK(!ws.editorCamera&&view.frame().rgba!=original);
        click(info.cameraMode);CHECK(ws.editorCamera==OrbitCamera{}&&view.frame().rgba==original);
        CHECK(ws.document.entities()==initial&&!ws.unsaved()&&ws.document.selection()==3);
        std::cout<<"PASS actual camera toolbar and right/middle mouse drags, wheel zoom, focus/reset, switch authored camera, unchanged document and clean state\n";
        ImGui::DestroyContext();return 0;
    }catch(const std::exception& e){std::cerr<<e.what()<<"\n";ImGui::DestroyContext();return 1;}
}
