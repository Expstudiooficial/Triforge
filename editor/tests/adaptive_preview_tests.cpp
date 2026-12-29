#include "triforge/adaptive_preview.hpp"
#include "triforge/editor_workspace.hpp"
#include "triforge/scene_presets.hpp"
#include "triforge/software_viewport.hpp"
#include <iostream>
#include <stdexcept>
using namespace triforge::editor;
using namespace triforge::runtime;
#define CHECK(x) do{if(!(x))throw std::runtime_error(std::string("failed: ")+#x);}while(false)
int main(){
    try{
        AdaptiveQuality budget;PostEffects post;post.bloom=true;post.fxaa=true;
        auto initial=adaptivePreviewProfile(budget,.85f,post);CHECK(initial.width==640&&initial.height==480&&initial.rendering.pbr&&!initial.rendering.post.bloom&&initial.rendering.post.fxaa);
        auto scene=makeNeonStudio();auto saved=scene.entities();SoftwareViewport view;std::string err;
        CHECK(view.refresh(scene,initial.width,initial.height,err,{},initial.rendering));
        auto first=view.diagnostics();CHECK(first.width==640&&first.renderMilliseconds>0);
        // Actual render time accepted once; repeated cached frame cannot bias.
        budget.observe({1,first.renderMilliseconds,!first.cacheHit});
        CHECK(view.refresh(scene,initial.width,initial.height,err,{},initial.rendering)&&view.diagnostics().cacheHit);
        budget.observe({2,view.diagnostics().renderMilliseconds,!view.diagnostics().cacheHit});
        CHECK(budget.stats().accepted==1&&budget.stats().ignored==1);
        // Deterministic stress fixture; no claim that these are measured GPU timings.
        budget.reset();for(unsigned i=1;i<=4;++i)budget.observe({i,100,true});
        auto low=adaptivePreviewProfile(budget,.85f,post);
        CHECK(low.width==480&&low.height==360&&low.rendering.shadowMapSize==256&&low.rendering.pbr&&!low.rendering.post.bloom&&!low.rendering.post.fxaa);
        CHECK(view.refresh(scene,low.width,low.height,err,{},low.rendering));auto d=view.diagnostics();
        CHECK(d.width==480&&d.height==360&&d.renderMilliseconds>0&&scene.entities()==saved);
        AdaptiveQuality fast;for(unsigned i=1;i<=24;++i)fast.observe({i,5,true});
        auto high=adaptivePreviewProfile(fast,.85f,post);CHECK(high.width==800&&high.height==600&&high.rendering.post.bloom&&high.rendering.post.fxaa);
        CHECK(view.refresh(scene,high.width,high.height,err,{},high.rendering)&&view.diagnostics().postApplied);
        std::cout<<"PASS actual v0.9 frame cost "<<first.renderMilliseconds<<"ms (640x480), "<<d.renderMilliseconds<<"ms (480x360); adaptive plans, cache sample rejection, HDR effects restored; project unchanged\n";
        // Actual UI picker exposes Auto only when the runtime extension is available.
        ImGui::CreateContext();
        auto& io=ImGui::GetIO();io.DisplaySize={1280,800};io.DeltaTime=1.f/60;io.IniFilename=nullptr;
        unsigned char* atlas=nullptr;int aw=0,ah=0;io.Fonts->GetTexDataAsRGBA32(&atlas,&aw,&ah);io.Fonts->SetTexID(1);
        CHECK(atlas!=nullptr);applyEditorTheme();Workspace ws;ws.qualityAvailable=true;ws.adaptiveAvailable=true;ws.adaptiveTier="Low";
        auto frame=[&](){ImGui::NewFrame();auto info=drawEditorWorkspace(ws);ImGui::Render();return info;};
        auto info=frame();info=frame();auto click=[&](WidgetBounds b){
            CHECK(b.max.x>b.min.x);io.AddMousePosEvent((b.min.x+b.max.x)*.5f,(b.min.y+b.max.y)*.5f);frame();
            io.AddMouseButtonEvent(0,true);frame();io.AddMouseButtonEvent(0,false);info=frame();info=frame();
        };
        click(info.qualityPicker);CHECK(info.qualityOptions.size()==4);click(info.qualityOptions[3]);CHECK(ws.previewQuality==PreviewQuality::Auto);
        click(info.qualityPicker);click(info.qualityOptions[1]);CHECK(ws.previewQuality==PreviewQuality::Balanced&&!ws.unsaved());
        ImGui::DestroyContext();std::cout<<"PASS actual Auto/Balanced dropdown pointer interactions\n";return 0;
    }catch(const std::exception& e){std::cerr<<e.what()<<"\n";if(ImGui::GetCurrentContext())ImGui::DestroyContext();return 1;}
}
