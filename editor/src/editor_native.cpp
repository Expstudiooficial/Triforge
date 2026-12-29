#include "triforge/editor_workspace.hpp"
#include "triforge/native_input.hpp"
#include "triforge/software_viewport.hpp"
#include "triforge/direct_viewport.hpp"
#ifdef TRIFORGE_HAS_ADAPTIVE_QUALITY
#include "triforge/adaptive_preview.hpp"
#endif
#include "triforge/physics_preview.hpp"
#include <cstdio>
#include "engine/RendererHost.h"
#include "engine/Platform.h"
#include <imgui.h>
#include "imgui_impl_opengl3.h"
#if defined(_WIN32)
// Current Muse host is X11-only; executable politely refuses elsewhere.
#endif
#include "imgui_impl_opengl3_loader.h"
#include <algorithm>
#include <charconv>
#include <chrono>
#include <fstream>
#include <filesystem>
#include <thread>
#include <iostream>
#include <string>
#include <vector>

using namespace triforge::editor;
namespace {
bool writeBackBuffer(const std::string& path,int width,int height){
    if(width<1||height<1||width>8192||height>8192)return false;
    std::vector<unsigned char> rgba(static_cast<std::size_t>(width)*height*4);
    glPixelStorei(GL_PACK_ALIGNMENT,1);
    glReadPixels(0,0,width,height,GL_RGBA,GL_UNSIGNED_BYTE,rgba.data());
    std::ofstream out(path,std::ios::binary);out<<"P6\n"<<width<<" "<<height<<"\n255\n";
    for(int y=height-1;y>=0;--y)for(int x=0;x<width;++x)out.write(reinterpret_cast<const char*>(rgba.data()+4*(static_cast<std::size_t>(y)*width+x)),3);
    return static_cast<bool>(out);
}
ImVec2 center(const WidgetBounds& b){return {(b.min.x+b.max.x)*.5f,(b.min.y+b.max.y)*.5f};}
struct ImGuiLifetime{
    bool backend=false;
    ImGuiLifetime(){ImGui::CreateContext();}
    ~ImGuiLifetime(){if(backend)ImGui_ImplOpenGL3_Shutdown();ImGui::DestroyContext();}
};
}
int main(int argc,char** argv){
    int framesLimit=0;bool smoke=false,directRequested=false;std::string font,screenshot,language="en";std::vector<std::string> localePacks;UpdateSource updateSource;std::filesystem::path dataDir;
    for(int i=1;i<argc;++i){
        std::string flag=argv[i];
        if(flag=="--smoke")smoke=true;
        else if(flag=="--direct-preview")directRequested=true;
        else if(flag=="--frames"&&i+1<argc){
            std::string number=argv[++i];auto result=std::from_chars(number.data(),number.data()+number.size(),framesLimit);
            if(result.ec!=std::errc{}||result.ptr!=number.data()+number.size()||framesLimit<1||framesLimit>10000){std::cerr<<"Invalid frame limit\n";return 2;}
        }else if(flag=="--data-dir"&&i+1<argc)dataDir=argv[++i];
        else if(flag=="--update-feed"&&i+1<argc)updateSource.https=argv[++i];
        else if(flag=="--update-manifest"&&i+1<argc)updateSource.local=argv[++i];
        else if(flag=="--language"&&i+1<argc)language=argv[++i];
        else if(flag=="--locale-pack"&&i+1<argc)localePacks.push_back(argv[++i]);
        else if(flag=="--font"&&i+1<argc)font=argv[++i];
        else if(flag=="--screenshot"&&i+1<argc)screenshot=argv[++i];
        else {std::cerr<<"Usage: triforge_editor_native [--frames N] [--smoke] [--direct-preview] [--font font.ttf] [--language en|sk] [--locale-pack file.tflang] [--data-dir absolute-path] [--update-feed HTTPS | --update-manifest file] [--screenshot output.ppm]\n";return 2;}
    }
    if(smoke)framesLimit=std::max(framesLimit,12);
    if(!screenshot.empty()&&!framesLimit){std::cerr<<"--screenshot requires --frames or --smoke\n";return 2;}
    std::string error;
    auto window=engine::createWindow(engine::WindowBackend::X11,{"TriForge Editor",1280,800,true},&error);
    if(!window){std::cerr<<"Native editor unavailable: "<<error<<"\n";return 3;}
    // Window owns GL context resources indirectly via RendererHost; ImGui backend
    // must shut down before RendererHost, and RendererHost before the window.
    engine::RendererHost host(*window);
    Workspace ws;SoftwareViewport view;DirectViewport direct;PhysicsPreview preview;UpdateChecker updater;PluginHost pluginHost(ws.document);
    auto syncPlugins=[&](){ws.activePlugins=pluginHost.plugins();ws.pluginCommands=pluginHost.commands();ws.pluginRenderers=pluginHost.previewRenderers();if(std::find(ws.pluginRenderers.begin(),ws.pluginRenderers.end(),ws.selectedPluginRenderer)==ws.pluginRenderers.end())ws.selectedPluginRenderer.clear();};
    ws.inspectPluginAction=[&](const std::string& path){std::string problem;ws.pluginCandidate=inspectPlugin(path,problem);ws.pluginStatus=ws.pluginCandidate?"Plugin inspected; review trust before loading":problem;};
    ws.loadPluginAction=[&](){if(ws.pluginCandidate&&!ws.previewActive){auto manifest=*ws.pluginCandidate;std::string problem;if(pluginHost.load(manifest,true,problem)){ws.pluginStatus="Plugin loaded";ws.pluginCandidate.reset();}else ws.pluginStatus=problem;syncPlugins();}};
    ws.unloadPluginAction=[&](){if(!ws.previewActive){std::string problem;ws.pluginStatus=pluginHost.unloadLast(problem)?"Plugin unloaded":problem;syncPlugins();}};
    ws.invokePluginAction=[&](const std::string& id){if(!ws.previewActive){std::string problem;if(ws.draftDirty()){ws.pluginStatus="Apply or reset inspector draft before plugin command";return;}ws.pluginStatus=pluginHost.invoke(id,problem)?"Plugin command completed":problem;if(!pluginHost.lastLog().empty())ws.pluginStatus+=" | "+pluginHost.lastLog();syncPlugins();}};
    if(!smoke||!dataDir.empty()){
        const auto path=dataDir.empty()?defaultDataRoot():dataDir;
        auto dirs=prepareDataPaths(path,error);
        if(!dirs){std::cerr<<error<<"\n";return 2;}
        const auto project=(dirs->projects/"scene.tfedit").string(),output=(dirs->exports/"scene.tfscene.json").string();
        if(project.size()>=ws.projectPath.size()||output.size()>=ws.exportPath.size()){std::cerr<<"Data path too long\n";return 2;}
        std::snprintf(ws.projectPath.data(),ws.projectPath.size(),"%s",project.c_str());
        std::snprintf(ws.exportPath.data(),ws.exportPath.size(),"%s",output.c_str());
    }
    if(!updateSource.https.empty()||!updateSource.local.empty()){
        ws.checkUpdates=[&](){updater.start(updateSource);ws.updateResult=updater.result();};
        if(!smoke)ws.checkUpdates();
    }
    for(const auto& path:localePacks){
        std::ifstream pack(path,std::ios::binary);
        if(!pack||!ws.locale.addPack(pack,error)){std::cerr<<"Language pack unavailable: "<<path<<" "<<error<<"\n";return 2;}
    }
    if(!ws.locale.select(language)){std::cerr<<"Unknown language: "<<language<<"\n";return 2;}
    auto syncPreview=[&](){ws.previewActive=preview.active();ws.previewPaused=preview.paused();ws.previewSteps=preview.steps();};
    ws.previewCommand=[&](PreviewCommand command){
        std::string problem;
        switch(command){
            case PreviewCommand::Start:
                ws.status=preview.start(ws.document,problem)?"Physics preview started (edit scene locked)":problem;break;
            case PreviewCommand::PauseResume:
                preview.pause(!preview.paused());ws.status=preview.paused()?"Physics preview paused":"Physics preview resumed";break;
            case PreviewCommand::Step:
                if(!preview.singleStep(problem))ws.status=problem;
                break;
            case PreviewCommand::Stop:
                preview.stop();ws.status="Physics preview stopped; project unchanged";break;
        }
        syncPreview();
    };
    ws.cameraNavigationAvailable=true;ws.qualityAvailable=true;ws.directAvailable=true;ws.directEnabled=directRequested;
#ifdef TRIFORGE_HAS_ULTRA
    ws.ultraAvailable=true;
#endif
#ifdef TRIFORGE_HAS_ADAPTIVE_QUALITY
    ws.adaptiveAvailable=true;triforge::runtime::AdaptiveQuality adaptive;
    bool wasAuto=false,autoDirect=false;
#endif
    ws.editorCamera=OrbitCamera{};
    auto initialQuality=qualityProfile(ws.previewQuality,ws.previewExposure,ws.previewPost);
    if(!view.refresh(ws.document,initialQuality.width,initialQuality.height,error,ws.editorCamera,initialQuality.rendering)){std::cerr<<error<<"\n";return 1;}
    auto texture=host.uploadCpuFrame(view.frame().rgba.data(),initialQuality.width,initialQuality.height,view.frame().revision);
    std::uint64_t uploadSequence=view.frame().revision,lastSourceRevision=view.frame().revision;std::string lastSource="builtin";
    if(!texture.ok){std::cerr<<"GL texture initialization failed: "<<texture.error<<"\n";return 1;}
    ImGuiLifetime imgui;
    auto& io=ImGui::GetIO();io.IniFilename=nullptr;
    if(font.empty()&&std::filesystem::exists("/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf"))font="/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf";
    static const ImWchar latinRanges[]={0x0020,0x024f,0x2000,0x206f,0x20a0,0x20cf,0};
    ImFontGlyphRangesBuilder rangeBuilder;rangeBuilder.AddRanges(latinRanges);
    const auto localizedGlyphs=ws.locale.glyphText();rangeBuilder.AddText(localizedGlyphs.c_str());
    ImVector<ImWchar> glyphRanges;rangeBuilder.BuildRanges(&glyphRanges);
    if(!font.empty()&&!io.Fonts->AddFontFromFileTTF(font.c_str(),15,nullptr,glyphRanges.Data)){std::cerr<<"Could not load font\n";return 1;}
    applyEditorTheme();
    if(!ImGui_ImplOpenGL3_Init("#version 330")){std::cerr<<"ImGui GL initialization failed\n";return 1;}
    imgui.backend=true;
    NativeInputAdapter input;WorkspaceFrameInfo info{};
    auto last=std::chrono::steady_clock::now();
    const auto initial=ws.document.entities().size();int presented=0;std::vector<uint8_t> directInitial,directCreated,directRestored;
    for(;window->isOpen()&&(!framesLimit||presented<framesLimit);){
        std::vector<engine::Event> events;window->pollEvents(events);for(const auto& e:events)input.feed(e,io);
        if(!window->isOpen())break;
        if(updater.poll()){ws.updateResult=updater.result();if(ws.updateResult.state==UpdateState::Available)ws.updatePrompt=true;}
        const int frame=presented;
        if(smoke){
            if(frame==2){const auto p=center(info.addCube);io.AddMousePosEvent(p.x,p.y);}
            if(frame==3)io.AddMouseButtonEvent(0,true);
            if(frame==4)io.AddMouseButtonEvent(0,false);
            if(frame==6){if(ws.document.entities().size()!=initial+1){std::cerr<<"Smoke create failed\n";return 1;}const auto p=center(info.undo);io.AddMousePosEvent(p.x,p.y);}
            if(frame==7)io.AddMouseButtonEvent(0,true);
            if(frame==8)io.AddMouseButtonEvent(0,false);
            if(frame==10&&ws.document.entities().size()!=initial){std::cerr<<"Smoke undo failed\n";return 1;}
        }
        const int width=window->width(),height=window->height();
        if(width<1||height<1){std::this_thread::sleep_for(std::chrono::milliseconds(16));continue;}
        const auto now=std::chrono::steady_clock::now();
        const auto elapsed=std::chrono::duration<double>(now-last).count();last=now;
        if(!preview.advance(elapsed,error))ws.status=error;
        syncPreview();
        const auto& displayed=preview.document()?*preview.document():ws.document;
        auto profile=qualityProfile(ws.previewQuality,ws.previewExposure,ws.previewPost);
#ifdef TRIFORGE_HAS_ADAPTIVE_QUALITY
        const bool automatic=ws.previewQuality==PreviewQuality::Auto&&ws.selectedPluginRenderer.empty();
        const bool directOnStart=ws.directEnabled;
        if(automatic){
            if(!wasAuto||autoDirect!=directOnStart)adaptive.reset();
            autoDirect=directOnStart;
            profile=adaptivePreviewProfile(adaptive,ws.previewExposure,ws.previewPost);
            ws.adaptiveTier=triforge::runtime::qualityTierName(adaptive.stats().tier);
            ws.adaptiveAverageMs=adaptive.stats().averageMilliseconds;
            ws.adaptiveTargetMs=adaptive.stats().targetMilliseconds;
            ws.adaptiveSamples=adaptive.stats().accepted;
        }
        wasAuto=automatic;
#endif
        auto upload=[&](const std::string& source,std::uint64_t revision,const std::vector<uint8_t>& rgba,int w,int h){
            if(source!=lastSource||revision!=lastSourceRevision)++uploadSequence;
            auto uploaded=host.uploadCpuFrame(rgba.data(),w,h,uploadSequence);
            if(uploaded.ok&&!uploaded.flipY){
                lastSource=source;lastSourceRevision=revision;texture=uploaded;ws.viewportFlipY=false;
                ws.viewportTexture=static_cast<ImTextureID>(uploaded.textureId);
                ws.viewportTextureSize={static_cast<float>(uploaded.width),static_cast<float>(uploaded.height)};
                return true;
            }
            error=uploaded.error.empty()?"Unexpected texture orientation":uploaded.error;return false;
        };
        bool rendered=false;
        if(!ws.selectedPluginRenderer.empty()){
            const auto* pluginFrame=pluginHost.renderPreview(ws.selectedPluginRenderer,displayed,profile.width,profile.height,ws.editorCamera,profile.rendering,error);
            if(pluginFrame&&upload(ws.selectedPluginRenderer,pluginFrame->revision,pluginFrame->rgba,pluginFrame->width,pluginFrame->height)){
                rendered=true;ws.previewDiagnostics.reset();
                ws.viewportLabel=ws.selectedPluginRenderer+" | "+std::to_string(pluginFrame->milliseconds)+" ms";
                ws.viewportPick={};ws.viewportGizmo={};ws.viewportFocus={};
            }
        }else{
            if(ws.directEnabled&&!profile.rendering.ultra){
                auto backend=[&](const engine::Scene& scene,engine::Entity camera,int w,int h,const engine::RenderSettings& settings){
                    return host.renderSceneToTexture(scene,camera,w,h,settings);
                };
                if(direct.refresh(displayed,profile.width,profile.height,ws.editorCamera,profile.rendering,backend,error)){
                    texture=direct.texture();auto diagnostics=direct.diagnostics();auto revision=diagnostics.revision;
                    rendered=true;ws.previewDiagnostics=diagnostics;ws.viewportFlipY=texture.flipY;
                    ws.viewportTexture=static_cast<ImTextureID>(texture.textureId);
                    ws.viewportTextureSize={static_cast<float>(texture.width),static_cast<float>(texture.height)};
                    ws.viewportLabel=std::string(ws.locale.text("Direct OpenGL preview"))+" | "+host.rendererName();
                    ws.viewportPick=[&direct,revision](double u,double v){return direct.pick(u,v,revision);};
                    ws.viewportGizmo=[&direct,revision](EntityId id){return direct.gizmo(id,revision);};
                    ws.viewportFocus=[&direct,revision](EntityId id){return direct.worldPivot(id,revision);};
                    if(smoke&&directRequested&&(frame==0||frame==6||frame==10)){
                        auto& pixels=frame==0?directInitial:frame==6?directCreated:directRestored;
                        if(!host.readTexture(texture,pixels,&error)){std::cerr<<"Direct smoke readback failed: "<<error<<"\n";return 1;}
                    }
                }else{
                    if(smoke&&directRequested){std::cerr<<"Direct preview smoke failed: "<<error<<"\n";return 1;}
                    ws.directEnabled=false;ws.status="Direct preview unavailable; CPU fallback: "+error;
                }
            }
            if(!rendered&&view.refresh(displayed,profile.width,profile.height,error,ws.editorCamera,profile.rendering)){
            const auto& f=view.frame();
            if(upload("builtin",f.revision,f.rgba,f.width,f.height)){
                rendered=true;const auto revision=f.revision;ws.previewDiagnostics=view.diagnostics();
                ws.viewportLabel=std::string(ws.locale.text("CPU scene preview"))+" | "+host.rendererName();
                if(f.ultraScale)ws.viewportLabel+=" | Ultra "+std::to_string(f.ultraScale)+"x";
                ws.viewportPick=[&view,revision](double u,double v){return view.pick(u,v,revision);};
                ws.viewportGizmo=[&view,revision](EntityId id){return view.translationGizmo(id,revision);};
                ws.viewportFocus=[&view,revision](EntityId id){return view.worldPivot(id,revision);};
            }
        }
        }
        if(!rendered){ws.previewDiagnostics.reset();ws.viewportFlipY=false;ws.viewportTexture=0;ws.viewportPick={};ws.viewportGizmo={};ws.viewportFocus={};ws.viewportLabel=error;}
        io.DeltaTime=std::clamp(static_cast<float>(elapsed),.001f,.1f);
        io.DisplaySize={static_cast<float>(width),static_cast<float>(height)};
        ImGui_ImplOpenGL3_NewFrame();ImGui::NewFrame();
        info=drawEditorWorkspace(ws);ImGui::Render();
        glViewport(0,0,width,height);glDisable(GL_SCISSOR_TEST);glClearColor(.025f,.028f,.034f,1);glClear(GL_COLOR_BUFFER_BIT);
        ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
        if(!screenshot.empty()&&frame+1==framesLimit&&!writeBackBuffer(screenshot,width,height)){std::cerr<<"Screenshot failed\n";return 1;}
        if(!host.present(&error)){std::cerr<<"Present failed: "<<error<<"\n";return 1;}
#ifdef TRIFORGE_HAS_ADAPTIVE_QUALITY
        if(automatic&&directOnStart==ws.directEnabled&&rendered&&ws.previewDiagnostics){
            const auto duration=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-now).count();
            adaptive.observe({static_cast<std::uint64_t>(presented+1),duration,!ws.previewDiagnostics->cacheHit});
        }
#endif
        ++presented;
    }
    if(smoke){
        if(directRequested){
            if(presented<11||host.fboRenderCount()<3||!texture.flipY||directInitial.empty()||
               directInitial==directCreated||directRestored!=directInitial){
                std::cerr<<"Direct native smoke checks failed\n";return 1;
            }
            std::cout<<"PASS actual direct GL FBO presentation, create/undo, changed and restored texture readback\n";
        }else{
            std::vector<std::uint8_t> readback;
            if(presented<11||host.uploadCount()<3||!host.readTexture(texture,readback,&error)||readback!=view.frame().rgba){
                std::cerr<<"Native smoke checks failed: "<<error<<"\n";return 1;
            }
            std::cout<<"PASS actual GL presentation, editor create/undo and exact uploaded scene texture readback\n";
        }
    }
    std::cout<<"Native editor frames: "<<presented<<", viewport texture uploads: "<<host.uploadCount()<<", direct FBO renders: "<<host.fboRenderCount()<<", renderer: "<<host.rendererName()<<"\n";
    return 0;
}
