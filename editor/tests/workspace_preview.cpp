// Diagnostic-only CPU rasterizer of ImGui draw data; not the TriForge game renderer.
#include "triforge/editor_workspace.hpp"
#include "triforge/scene_presets.hpp"
#include <imgui.h>
#ifdef TRIFORGE_PREVIEW_WITH_RUNTIME
#include "triforge/software_viewport.hpp"
#endif
#include <algorithm>
#include <cmath>
#include <fstream>
#include <iostream>
#include <vector>
namespace {
float cross(ImVec2 a,ImVec2 b,ImVec2 c){return (b.x-a.x)*(c.y-a.y)-(b.y-a.y)*(c.x-a.x);}
float channel(ImU32 c,unsigned shift){return static_cast<float>((c>>shift)&255);}
void rasterize(const ImDrawData& draw,const unsigned char* atlas,int aw,int ah,std::vector<unsigned char>& output,int width,int height,const unsigned char* scene=nullptr,int sw=0,int sh=0){
    for(int listIndex=0;listIndex<draw.CmdListsCount;++listIndex){
        const auto* list=draw.CmdLists[listIndex];
        for(const auto& command:list->CmdBuffer){
            if(command.UserCallback)continue;
            const unsigned char* texture=atlas;int tw=aw,th=ah;
            if(command.GetTexID()==2&&scene&&sw>0&&sh>0){texture=scene;tw=sw;th=sh;}
            else if(command.GetTexID()!=1)continue;
            const int cx0=std::max(0,static_cast<int>(std::floor(command.ClipRect.x)));
            const int cy0=std::max(0,static_cast<int>(std::floor(command.ClipRect.y)));
            const int cx1=std::min(width,static_cast<int>(std::ceil(command.ClipRect.z)));
            const int cy1=std::min(height,static_cast<int>(std::ceil(command.ClipRect.w)));
            for(unsigned k=0;k+2<command.ElemCount;k+=3){
                const auto& a=list->VtxBuffer[list->IdxBuffer[command.IdxOffset+k]+command.VtxOffset];
                const auto& b=list->VtxBuffer[list->IdxBuffer[command.IdxOffset+k+1]+command.VtxOffset];
                const auto& c=list->VtxBuffer[list->IdxBuffer[command.IdxOffset+k+2]+command.VtxOffset];
                const float area=cross(a.pos,b.pos,c.pos);if(std::abs(area)<1e-6f)continue;
                int x0=std::max(cx0,static_cast<int>(std::floor(std::min({a.pos.x,b.pos.x,c.pos.x}))));
                int y0=std::max(cy0,static_cast<int>(std::floor(std::min({a.pos.y,b.pos.y,c.pos.y}))));
                int x1=std::min(cx1,static_cast<int>(std::ceil(std::max({a.pos.x,b.pos.x,c.pos.x}))));
                int y1=std::min(cy1,static_cast<int>(std::ceil(std::max({a.pos.y,b.pos.y,c.pos.y}))));
                for(int y=y0;y<y1;++y)for(int x=x0;x<x1;++x){
                    const ImVec2 p{x+.5f,y+.5f};
                    const float u=cross(b.pos,c.pos,p)/area,v=cross(c.pos,a.pos,p)/area,w=1-u-v;
                    if(u<0||v<0||w<0)continue;
                    const float tu=u*a.uv.x+v*b.uv.x+w*c.uv.x,tv=u*a.uv.y+v*b.uv.y+w*c.uv.y;
                    int tx=std::clamp(static_cast<int>(tu*tw),0,tw-1),ty=std::clamp(static_cast<int>(tv*th),0,th-1);
                    const auto* tex=texture+4*(ty*tw+tx);
                    const float alpha=(u*channel(a.col,IM_COL32_A_SHIFT)+v*channel(b.col,IM_COL32_A_SHIFT)+w*channel(c.col,IM_COL32_A_SHIFT))*tex[3]/(255.f*255.f);
                    const unsigned shifts[]{IM_COL32_R_SHIFT,IM_COL32_G_SHIFT,IM_COL32_B_SHIFT};
                    for(int i=0;i<3;++i){
                        const float color=(u*channel(a.col,shifts[i])+v*channel(b.col,shifts[i])+w*channel(c.col,shifts[i]))*tex[i]/255.f;
                        auto& dest=output[(y*width+x)*3+i];dest=static_cast<unsigned char>(std::clamp(color*alpha+dest*(1-alpha),0.f,255.f));
                    }
                }
            }
        }
    }
}
}
int main(int argc,char** argv){
    if(argc<2||argc>5){std::cerr<<"Usage: workspace_preview output.ppm [font.ttf] [en|sk] [--studio|--neon]\n";return 2;}
    constexpr int width=1280,height=800;
    ImGui::CreateContext();
    auto& io=ImGui::GetIO();io.DisplaySize={width,height};io.DeltaTime=1.f/60;io.IniFilename=nullptr;
    static const ImWchar ranges[]={0x20,0x24f,0x2000,0x206f,0x20a0,0x20cf,0};
    if(argc>=3&&!io.Fonts->AddFontFromFileTTF(argv[2],14.0f,nullptr,ranges)){ImGui::DestroyContext();return 1;}
    unsigned char* atlas=nullptr;int aw=0,ah=0;io.Fonts->GetTexDataAsRGBA32(&atlas,&aw,&ah);io.Fonts->SetTexID(1);
    triforge::editor::applyEditorTheme();triforge::editor::Workspace ws;
    if(argc>=4&&!ws.locale.select(argv[3])){ImGui::DestroyContext();return 2;}
    const bool studio=argc==5&&std::string(argv[4])=="--studio";
    const bool neon=argc==5&&std::string(argv[4])=="--neon";
    if(argc==5&&!studio&&!neon){ImGui::DestroyContext();return 2;}
    if(studio){ws.document=triforge::editor::makeMaterialStudio();ws.status="Material Studio loaded (unsaved)";}
    if(neon){ws.document=triforge::editor::makeNeonStudio();ws.status="Neon Studio loaded (unsaved)";ws.previewPost.bloom=true;ws.previewPost.fxaa=true;ws.previewPost.vignette=.25f;}
    const unsigned char* scenePixels=nullptr;int sceneWidth=0,sceneHeight=0;
#ifdef TRIFORGE_PREVIEW_WITH_RUNTIME
    triforge::editor::SoftwareViewport viewport;std::string error;
    ws.cameraNavigationAvailable=true;ws.qualityAvailable=true;ws.editorCamera=triforge::editor::OrbitCamera{};
    if(studio){ws.editorCamera->target={0,.9,0};ws.editorCamera->yawDegrees=0;ws.editorCamera->pitchDegrees=12;ws.editorCamera->distance=6.5;}
    if(neon){ws.editorCamera->target={0,1.1,0};ws.editorCamera->yawDegrees=0;ws.editorCamera->pitchDegrees=8;ws.editorCamera->distance=6.5;}
    auto profile=triforge::editor::qualityProfile(ws.previewQuality,ws.previewExposure,ws.previewPost);
    if(!viewport.refresh(ws.document,profile.width,profile.height,error,ws.editorCamera,profile.rendering)){std::cerr<<error<<"\n";ImGui::DestroyContext();return 1;}
    ws.previewDiagnostics=viewport.diagnostics();
    const auto& scene=viewport.frame();scenePixels=scene.rgba.data();sceneWidth=scene.width;sceneHeight=scene.height;
    ws.viewportTexture=2;ws.viewportTextureSize={static_cast<float>(scene.width),static_cast<float>(scene.height)};
    ws.viewportLabel=std::string(ws.locale.text("CPU scene preview"))+" | 640 x 480";
    const auto revision=scene.revision;
    ws.viewportGizmo=[&](triforge::editor::EntityId id){return viewport.translationGizmo(id,revision);};
    ws.viewportFocus=[&](triforge::editor::EntityId id){return viewport.worldPivot(id,revision);};
#endif
    for(int i=0;i<3;++i){ImGui::NewFrame();triforge::editor::drawEditorWorkspace(ws);ImGui::Render();}
    auto* draw=ImGui::GetDrawData();std::vector<unsigned char> image(width*height*3,20);
    rasterize(*draw,atlas,aw,ah,image,width,height,scenePixels,sceneWidth,sceneHeight);
    std::ofstream out(argv[1],std::ios::binary);out<<"P6\n"<<width<<" "<<height<<"\n255\n";out.write(reinterpret_cast<const char*>(image.data()),image.size());
    std::cout<<"Diagnostic UI frame: "<<draw->TotalVtxCount<<" vertices, "<<draw->TotalIdxCount<<" indices, "<<width<<"x"<<height<<"\n";
    ImGui::DestroyContext();return out?0:1;
}
