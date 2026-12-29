#include "triforge/editor_workspace.hpp"
#include "triforge/physics_preview.hpp"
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
        CHECK(atlas!=nullptr);applyEditorTheme();Workspace ws;SoftwareViewport view;PhysicsPreview preview;std::string err;
        auto t=ws.document.find(3)->transform;t.position[1]=3;CHECK(ws.document.setTransform(3,t));
        ws.projectFiles.markBaseline(ws.document);auto original=ws.document.entities();
        ws.cameraNavigationAvailable=true;ws.editorCamera=OrbitCamera{};ws.editorCamera->target={0,1.5,0};
        auto sync=[&](){ws.previewActive=preview.active();ws.previewPaused=preview.paused();ws.previewSteps=preview.steps();};
        ws.previewCommand=[&](PreviewCommand command){
            if(command==PreviewCommand::Start)CHECK(preview.start(ws.document,err));
            else if(command==PreviewCommand::PauseResume)preview.pause(!preview.paused());
            else if(command==PreviewCommand::Step)CHECK(preview.singleStep(err));
            else preview.stop();
            sync();
        };
        auto frame=[&](){
            CHECK(preview.advance(1./60,err));sync();
            CHECK(view.refresh(preview.document()?*preview.document():ws.document,320,240,err,ws.editorCamera));auto revision=view.frame().revision;
            ws.viewportTexture=2;ws.viewportTextureSize={320,240};ws.viewportPick=[&,revision](double u,double v){return view.pick(u,v,revision);};
            ws.viewportGizmo=[&,revision](EntityId id){return view.translationGizmo(id,revision);};
            ImGui::NewFrame();auto info=drawEditorWorkspace(ws);ImGui::Render();return info;
        };
        auto info=frame();info=frame();auto before=view.frame().rgba;
        auto click=[&](WidgetBounds b){
            CHECK(b.max.x>b.min.x);io.AddMousePosEvent((b.min.x+b.max.x)*.5f,(b.min.y+b.max.y)*.5f);frame();
            io.AddMouseButtonEvent(0,true);frame();io.AddMouseButtonEvent(0,false);info=frame();info=frame();
        };
        click(info.playPreview);CHECK(ws.previewActive&&!ws.previewPaused);
        for(int i=0;i<25;++i)info=frame();
        CHECK(view.frame().rgba!=before);
        click(info.addCube);CHECK(ws.document.entities()==original&&!ws.unsaved());
        click(info.pausePreview);CHECK(ws.previewPaused);auto steps=preview.steps();auto pausedFrame=view.frame().rgba;
        info=frame();info=frame();CHECK(preview.steps()==steps&&view.frame().rgba==pausedFrame);
        click(info.stepPreview);CHECK(preview.steps()==steps+1);
        click(info.pausePreview);CHECK(!preview.paused());click(info.stopPreview);
        CHECK(!ws.previewActive&&ws.document.entities()==original&&!ws.unsaved()&&view.frame().rgba==before);
        std::cout<<"PASS actual Play/Pause/Step/Resume/Stop controls, edit lock and original render restored\n";
        ImGui::DestroyContext();return 0;
    }catch(const std::exception& e){std::cerr<<e.what()<<"\n";ImGui::DestroyContext();return 1;}
}
