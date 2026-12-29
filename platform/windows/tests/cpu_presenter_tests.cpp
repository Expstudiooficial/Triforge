#include "triforge/cpu_imgui_presenter.hpp"
#include <iostream>
using namespace triforge::platform;
int main(){
    struct Context {Context(){ImGui::CreateContext();}~Context(){ImGui::DestroyContext();}} context;
    auto& io=ImGui::GetIO();io.IniFilename=nullptr;io.DisplaySize={16,16};io.DeltaTime=1.f/60.f;
    unsigned char* atlas=nullptr;int aw=0,ah=0;
    io.Fonts->GetTexDataAsRGBA32(&atlas,&aw,&ah);io.Fonts->SetTexID(1);
    const std::uint8_t image[]{255,0,0,255,0,255,0,255,0,0,255,255,255,255,255,255};
    CpuTexture textures[]={{1,aw,ah,{atlas,std::size_t(aw)*ah*4}},{2,2,2,image}};
    CpuFrame frame;
    ImGui::NewFrame();
    auto* list=ImGui::GetBackgroundDrawList();
    list->PushClipRect({2,2},{10,10},true);list->AddImage(2,{2,2},{10,10});
    list->PopClipRect();
    list->AddRectFilled({10,2},{14,6},IM_COL32(255,255,255,128));
    ImGui::Render();
    if(!composeImGui(*ImGui::GetDrawData(),textures,frame)||frame.width!=16||frame.height!=16)return 1;
    auto pixel=[&](int x,int y,int c){return frame.bgra[(y*16+x)*4+c];};
    if(pixel(0,0,0)!=23||pixel(2,2,2)!=255||pixel(2,2,0)!=0||
       pixel(9,2,1)!=255||pixel(2,9,0)!=255||pixel(9,9,2)!=255||
       pixel(10,9,0)!=23){std::cerr<<"Texture orientation/clip failed\n";return 2;}
    // A solid translucent quad should not be double-blended on the shared edge.
    for(int y=2;y<6;++y)for(int x=10;x<14;++x)
        if(pixel(x,y,2)<135||pixel(x,y,2)>138||pixel(x,y,3)!=255){
            std::cerr<<"Shared-edge alpha coverage failed\n";return 3;
        }
    if(composeImGui(*ImGui::GetDrawData(),{},frame)||frame.reset(8192,8192)||frame.reset(-1,5)){
        std::cerr<<"Invalid texture/frame bounds accepted\n";return 4;
    }
    std::cout<<"CPU UI presenter orientation, clipping, alpha coverage and limits passed\n";
}
