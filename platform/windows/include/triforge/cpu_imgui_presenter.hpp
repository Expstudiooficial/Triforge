#pragma once
#include <imgui.h>
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <span>
#include <vector>

namespace triforge::platform {
// A bounded top-down BGRA8 framebuffer suitable for the Win32 DIB API.
// Texture pixels are tightly packed RGBA8, borrowed for the call only.
struct CpuTexture { ImTextureID id{}; int width=0,height=0; std::span<const std::uint8_t> rgba; };
struct CpuFrame {
    int width=0,height=0;
    std::vector<std::uint8_t> bgra;
    bool reset(int w,int h) {
        if(w<=0||h<=0||w>8192||h>8192||std::uint64_t(w)*h>16'777'216)return false;
        width=w;height=h;
        bgra.resize(static_cast<std::size_t>(w)*h*4);
        for(std::size_t i=0;i<bgra.size();i+=4) { bgra[i]=23;bgra[i+1]=20;bgra[i+2]=18;bgra[i+3]=255; }
        return true;
    }
};
namespace detail {
struct Point {float x,y;};
inline float edge(Point a,Point b,Point p) noexcept {
    return (b.x-a.x)*(p.y-a.y)-(b.y-a.y)*(p.x-a.x);
}
// Pixel center coverage with exactly one owner for shared triangle edges.
inline bool topLeft(Point a,Point b) noexcept {
    return b.y<a.y || (b.y==a.y && b.x>a.x);
}
inline bool covers(float v,Point a,Point b) noexcept {return v>0 || (v==0&&topLeft(a,b));}
inline float channel(ImU32 c,unsigned shift) noexcept {return static_cast<float>((c>>shift)&255);}
inline bool valid(const CpuTexture& t) noexcept {
    return t.width>0&&t.height>0&&t.width<=8192&&t.height<=8192&&
        t.rgba.size()==std::size_t(t.width)*t.height*4;
}
inline int clip(float value,int max,bool high) noexcept {
    return static_cast<int>(high?std::ceil(std::clamp(value,0.f,static_cast<float>(max))):
                                 std::floor(std::clamp(value,0.f,static_cast<float>(max))));
}
inline float sample(const CpuTexture& t,float x,float y,int c) noexcept {
    // Clamp to the texture; interpolate in the same RGBA8 space as conventional
    // ImGui backends. Runtime HDR/tone mapping has already completed.
    x=std::clamp(x*static_cast<float>(t.width)-.5f,0.f,static_cast<float>(t.width-1));
    y=std::clamp(y*static_cast<float>(t.height)-.5f,0.f,static_cast<float>(t.height-1));
    const auto ix=static_cast<int>(x),iy=static_cast<int>(y);
    const auto ix1=std::min(ix+1,t.width-1),iy1=std::min(iy+1,t.height-1);
    const float fx=x-ix,fy=y-iy;
    const auto read=[&](int a,int b){return static_cast<float>(t.rgba[(std::size_t(b)*t.width+a)*4+c]);};
    return ((1-fx)*read(ix,iy)+fx*read(ix1,iy))*(1-fy)+((1-fx)*read(ix,iy1)+fx*read(ix1,iy1))*fy;
}
}
// Render only known, host-owned texture IDs. User callbacks are not executed.
// Returns false on malformed input rather than reading arbitrary mesh memory.
inline bool composeImGui(const ImDrawData& draw,std::span<const CpuTexture> textures,CpuFrame& output) {
    using namespace detail;
    if(!draw.Valid||!std::isfinite(draw.DisplaySize.x)||!std::isfinite(draw.DisplaySize.y)||
        !std::isfinite(draw.DisplayPos.x)||!std::isfinite(draw.DisplayPos.y)||
        !std::isfinite(draw.FramebufferScale.x)||!std::isfinite(draw.FramebufferScale.y)||
        draw.FramebufferScale.x<=0||draw.FramebufferScale.y<=0||
        draw.DisplaySize.x<=0||draw.DisplaySize.y<=0||draw.CmdListsCount<0||
        draw.CmdListsCount!=draw.CmdLists.Size)return false;
    const auto fw=draw.DisplaySize.x*draw.FramebufferScale.x,fh=draw.DisplaySize.y*draw.FramebufferScale.y;
    if(!std::isfinite(fw)||!std::isfinite(fh)||fw<1||fh<1||fw>8192||fh>8192||
        !output.reset(static_cast<int>(fw),static_cast<int>(fh)))return false;
    const auto pos=[&](ImVec2 p){return Point{(p.x-draw.DisplayPos.x)*draw.FramebufferScale.x,
                                              (p.y-draw.DisplayPos.y)*draw.FramebufferScale.y};};
    const auto finite=[](Point p){return std::isfinite(p.x)&&std::isfinite(p.y)&&
        std::abs(p.x)<1e7f&&std::abs(p.y)<1e7f;};
    for(int li=0;li<draw.CmdListsCount;++li){
        const auto* list=draw.CmdLists[li];
        if(!list)return false;
        for(const auto& cmd:list->CmdBuffer){
            if(cmd.UserCallback||cmd.ElemCount==0)continue;
            const auto tex=std::find_if(textures.begin(),textures.end(),[&](const auto& t){return t.id==cmd.GetTexID();});
            if(tex==textures.end()||!valid(*tex))return false;
            const auto clip0=pos({cmd.ClipRect.x,cmd.ClipRect.y});
            const auto clip1=pos({cmd.ClipRect.z,cmd.ClipRect.w});
            if(!finite(clip0)||!finite(clip1))return false;
            const int cx0=clip(clip0.x,output.width,false),cy0=clip(clip0.y,output.height,false);
            const int cx1=clip(clip1.x,output.width,true),cy1=clip(clip1.y,output.height,true);
            if(cx0>=cx1||cy0>=cy1)continue;
            if(cmd.ElemCount%3||std::uint64_t(cmd.IdxOffset)+cmd.ElemCount>static_cast<unsigned>(list->IdxBuffer.Size))
                return false;
            for(unsigned k=0;k<cmd.ElemCount;k+=3){
                const auto ia=std::uint64_t(cmd.VtxOffset)+list->IdxBuffer[cmd.IdxOffset+k];
                const auto ib=std::uint64_t(cmd.VtxOffset)+list->IdxBuffer[cmd.IdxOffset+k+1];
                const auto ic=std::uint64_t(cmd.VtxOffset)+list->IdxBuffer[cmd.IdxOffset+k+2];
                if(ia>=static_cast<unsigned>(list->VtxBuffer.Size)||ib>=static_cast<unsigned>(list->VtxBuffer.Size)||
                    ic>=static_cast<unsigned>(list->VtxBuffer.Size))return false;
                const auto *a=&list->VtxBuffer[static_cast<int>(ia)],*b=&list->VtxBuffer[static_cast<int>(ib)],*c=&list->VtxBuffer[static_cast<int>(ic)];
                auto A=pos(a->pos),B=pos(b->pos),C=pos(c->pos);
                if(!finite(A)||!finite(B)||!finite(C)||!finite({a->uv.x,a->uv.y})||
                    !finite({b->uv.x,b->uv.y})||!finite({c->uv.x,c->uv.y}))return false;
                auto area=edge(A,B,C);
                if(std::abs(area)<1e-6f)continue;
                if(area<0){std::swap(B,C);std::swap(b,c);area=-area;}
                const int x0=std::max(cx0,clip(std::min({A.x,B.x,C.x}),output.width,false));
                const int y0=std::max(cy0,clip(std::min({A.y,B.y,C.y}),output.height,false));
                const int x1=std::min(cx1,clip(std::max({A.x,B.x,C.x}),output.width,true));
                const int y1=std::min(cy1,clip(std::max({A.y,B.y,C.y}),output.height,true));
                constexpr unsigned shifts[]{IM_COL32_B_SHIFT,IM_COL32_G_SHIFT,IM_COL32_R_SHIFT,IM_COL32_A_SHIFT};
                for(int y=y0;y<y1;++y)for(int x=x0;x<x1;++x){
                    const Point p{x+.5f,y+.5f};
                    const auto e0=edge(B,C,p),e1=edge(C,A,p),e2=edge(A,B,p);
                    if(!covers(e0,B,C)||!covers(e1,C,A)||!covers(e2,A,B))continue;
                    const float u=e0/area,v=e1/area,w=e2/area;
                    const float tu=u*a->uv.x+v*b->uv.x+w*c->uv.x,tv=u*a->uv.y+v*b->uv.y+w*c->uv.y;
                    auto mixed=[&](unsigned shift){return u*channel(a->col,shift)+v*channel(b->col,shift)+w*channel(c->col,shift);};
                    const float alpha=mixed(shifts[3])*sample(*tex,tu,tv,3)/(255.f*255.f);
                    const int rgbaChannel[]{2,1,0};
                    auto* dst=&output.bgra[(std::size_t(y)*output.width+x)*4];
                    for(int i=0;i<3;++i){
                        const auto source=mixed(shifts[i])*sample(*tex,tu,tv,rgbaChannel[i])/255.f;
                        dst[i]=static_cast<std::uint8_t>(std::clamp(source*alpha+dst[i]*(1-alpha)+.5f,0.f,255.f));
                    }
                }
            }
        }
    }
    return true;
}
}
