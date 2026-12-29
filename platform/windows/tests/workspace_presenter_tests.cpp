// The platform's real CPU present path with the actual editor and runtime.
#include "triforge/cpu_imgui_presenter.hpp"
#include "triforge/editor_workspace.hpp"
#include "triforge/software_viewport.hpp"
#include <iostream>
#include <stdexcept>
using namespace triforge::editor;
using triforge::platform::CpuFrame;
using triforge::platform::CpuTexture;
#define CHECK(x) do{if(!(x))throw std::runtime_error(std::string("failed: ")+#x);}while(false)

int main(){
    struct Context {Context(){ImGui::CreateContext();}~Context(){ImGui::DestroyContext();}} context;
    try{
        auto& io=ImGui::GetIO();io.IniFilename=nullptr;io.DisplaySize={1280,800};io.DeltaTime=1.f/60;
        unsigned char* atlas=nullptr;int aw=0,ah=0;
        io.Fonts->GetTexDataAsRGBA32(&atlas,&aw,&ah);io.Fonts->SetTexID(1);
        CHECK(atlas!=nullptr);applyEditorTheme();Workspace ws;SoftwareViewport view;CpuFrame frame;
        std::string error;ws.cameraNavigationAvailable=true;ws.qualityAvailable=true;ws.editorCamera=OrbitCamera{};
        WorkspaceFrameInfo bounds;const auto initial=ws.document.entities();
        const auto step=[&](){
            const auto profile=qualityProfile(ws.previewQuality,ws.previewExposure,ws.previewPost);
            CHECK(view.refresh(ws.document,profile.width,profile.height,error,ws.editorCamera,profile.rendering));
            const auto& f=view.frame();ws.viewportTexture=2;ws.viewportTextureSize={float(f.width),float(f.height)};
            ws.viewportLabel="CPU scene preview";ws.previewDiagnostics=view.diagnostics();
            const CpuTexture textures[]={{1,aw,ah,{atlas,std::size_t(aw)*ah*4}},{2,f.width,f.height,f.rgba}};
            ImGui::NewFrame();bounds=drawEditorWorkspace(ws);ImGui::Render();
            CHECK(triforge::platform::composeImGui(*ImGui::GetDrawData(),textures,frame));
            CHECK(frame.bgra.size()==1280u*800u*4u);CHECK(ImGui::GetDrawData()->TotalVtxCount>1000);
        };
        step();step();const auto initialFrame=view.frame().rgba,initialUI=frame.bgra;
        const auto click=[&](WidgetBounds b){
            CHECK(b.max.x>b.min.x);io.AddMousePosEvent((b.min.x+b.max.x)*.5f,(b.min.y+b.max.y)*.5f);step();
            io.AddMouseButtonEvent(0,true);step();io.AddMouseButtonEvent(0,false);step();step();
        };
        click(bounds.addCube);CHECK(ws.document.entities().size()==initial.size()+1);
        CHECK(view.frame().rgba!=initialFrame&&frame.bgra!=initialUI);
        click(bounds.undo);CHECK(ws.document.entities()==initial);CHECK(view.frame().rgba==initialFrame);
        std::cout<<"PASS actual editor workspace + CPU compositor + runtime render; create/undo by widget input, exact restored scene pixels\n";
        return 0;
    }catch(const std::exception& e){std::cerr<<e.what()<<"\n";return 1;}
}
