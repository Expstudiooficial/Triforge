#include "triforge/editor_workspace.hpp"
#include "triforge/software_viewport.hpp"
#include <imgui.h>
#include <iostream>
#include <stdexcept>
#include <cmath>
using namespace triforge::editor;
#define CHECK(x) do{if(!(x))throw std::runtime_error(std::string("failed: ")+#x);}while(false)
int main(){
    ImGui::CreateContext();
    try{
        auto& io=ImGui::GetIO();io.DisplaySize={1280,800};io.DeltaTime=1.f/60;io.IniFilename=nullptr;
        unsigned char* atlas=nullptr;int aw=0,ah=0;io.Fonts->GetTexDataAsRGBA32(&atlas,&aw,&ah);io.Fonts->SetTexID(1);
        CHECK(atlas!=nullptr);applyEditorTheme();Workspace ws;SoftwareViewport view;std::string err;
        CHECK(view.refresh(ws.document,640,480,err));const auto revision=view.frame().revision;
        ws.viewportTexture=2;ws.viewportTextureSize={640,480};ws.viewportLabel="CPU preview";
        ws.viewportPick=[&](double u,double v){return view.pick(u,v,revision);};
        ws.viewportGizmo=[&](EntityId id){return view.translationGizmo(id,revision);};
        auto frame=[&](){ImGui::NewFrame();auto info=drawEditorWorkspace(ws);ImGui::Render();return info;};
        auto info=frame();info=frame();CHECK(ws.document.selection()==3);
        auto g=view.translationGizmo(3,revision);CHECK(g&&g->axes[0].visible);
        auto handle=info.gizmoHandles[0];CHECK(handle.max.x>handle.min.x);
        ImVec2 start{(handle.min.x+handle.max.x)/2,(handle.min.y+handle.max.y)/2};
        const auto before=ws.document.find(3)->transform;
        io.AddMousePosEvent(start.x,start.y);frame();io.AddMouseButtonEvent(0,true);frame();
        CHECK(ws.gizmoDrag.has_value());io.AddMousePosEvent(start.x+35,start.y);frame();
        CHECK(ws.document.find(3)->transform==before); // draft drag, not dozens of history entries.
        io.AddMouseButtonEvent(0,false);frame();CHECK(!ws.gizmoDrag);auto after=ws.document.find(3)->transform;
        CHECK(after.position[0]>before.position[0]&&after.position[1]==before.position[1]&&after.position[2]==before.position[2]);
        CHECK(ws.document.undo());CHECK(ws.document.find(3)->transform==before);
        // Escape cancels a held drag without creating a transaction.
        info=frame();handle=info.gizmoHandles[0];start={(handle.min.x+handle.max.x)/2,(handle.min.y+handle.max.y)/2};
        io.AddMousePosEvent(start.x,start.y);frame();io.AddMouseButtonEvent(0,true);frame();CHECK(ws.gizmoDrag);
        io.AddMousePosEvent(start.x+35,start.y);frame();io.AddKeyEvent(ImGuiKey_Escape,true);frame();CHECK(!ws.gizmoDrag);
        io.AddKeyEvent(ImGuiKey_Escape,false);io.AddMouseButtonEvent(0,false);frame();CHECK(ws.document.find(3)->transform==before);
        auto click=[&](WidgetBounds b){
            CHECK(b.max.x>b.min.x);io.AddMousePosEvent((b.min.x+b.max.x)/2,(b.min.y+b.max.y)/2);frame();
            io.AddMouseButtonEvent(0,true);frame();io.AddMouseButtonEvent(0,false);info=frame();info=frame();
        };
        auto dragX=[&](float pixels){
            info=frame();auto h=info.gizmoHandles[0];CHECK(h.max.x>h.min.x);
            auto origin=ImVec2{(h.min.x+h.max.x)/2,(h.min.y+h.max.y)/2};
            auto pivot=ImVec2{info.viewportImage.min.x+float(g->pivot.u)*(info.viewportImage.max.x-info.viewportImage.min.x),
                              info.viewportImage.min.y+float(g->pivot.v)*(info.viewportImage.max.y-info.viewportImage.min.y)};
            auto dx=origin.x-pivot.x,dy=origin.y-pivot.y;float len=std::hypot(dx,dy);CHECK(len>3);
            io.AddMousePosEvent(origin.x,origin.y);frame();io.AddMouseButtonEvent(0,true);frame();CHECK(ws.gizmoDrag);
            io.AddMousePosEvent(origin.x+dx/len*pixels,origin.y+dy/len*pixels);frame();CHECK(ws.document.find(3)->transform==before);
            io.AddMouseButtonEvent(0,false);info=frame();CHECK(!ws.gizmoDrag);return ws.document.find(3)->transform;
        };
        info=frame();click(info.transformTools[1]);CHECK(ws.transformTool==TransformTool::Rotate);
        click(info.snapTool);CHECK(ws.snapTransforms);
        auto turned=dragX(44);CHECK(turned.rotationDegrees[0]!=before.rotationDegrees[0]);
        CHECK(std::abs(turned.rotationDegrees[0]/15-std::round(turned.rotationDegrees[0]/15))<1e-6);
        CHECK(turned.position==before.position&&turned.scale==before.scale);
        CHECK(ws.document.undo());CHECK(ws.document.find(3)->transform==before);info=frame();
        click(info.transformTools[2]);CHECK(ws.transformTool==TransformTool::Scale);
        auto scaled=dragX(60);CHECK(scaled.scale[0]>before.scale[0]&&scaled.rotationDegrees==before.rotationDegrees&&scaled.position==before.position);
        CHECK(std::abs(scaled.scale[0]*10-std::round(scaled.scale[0]*10))<1e-6);
        CHECK(ws.document.undo());CHECK(ws.document.find(3)->transform==before);
        std::cout<<"PASS actual move/rotate/scale buttons and axis pointer drags, snapping, atomic release, single undo, Escape cancellation\n";
        ImGui::DestroyContext();return 0;
    }catch(const std::exception& e){std::cerr<<e.what()<<"\n";ImGui::DestroyContext();return 1;}
}
