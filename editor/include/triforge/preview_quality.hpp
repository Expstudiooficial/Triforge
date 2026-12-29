#pragma once
#include <cstddef>
#include <cstdint>
#include <cmath>
namespace triforge::editor {
enum class PreviewQuality { Draft, Balanced, High, Auto, Ultra };
struct PostEffects {
    bool bloom=false,fxaa=false;
    float bloomThreshold=1,bloomIntensity=.6f,vignette=0,saturation=1,contrast=1;
    bool operator==(const PostEffects&) const=default;
    bool valid() const{
        return std::isfinite(bloomThreshold)&&bloomThreshold>=0&&bloomThreshold<=10&&
            std::isfinite(bloomIntensity)&&bloomIntensity>=0&&bloomIntensity<=4&&
            std::isfinite(vignette)&&vignette>=0&&vignette<=1&&
            std::isfinite(saturation)&&saturation>=0&&saturation<=2&&
            std::isfinite(contrast)&&contrast>=0&&contrast<=2;
    }
};
struct PreviewRenderOptions {
    bool pbr=true,shadows=true,sky=true;
    int shadowMapSize=1024;
    float exposure=.85f;
    PostEffects post;
    bool ultra=false;
    bool operator==(const PreviewRenderOptions&) const=default;
    bool valid() const{
        return std::isfinite(exposure)&&exposure>=.2f&&exposure<=2.f&&
            (shadowMapSize==256||shadowMapSize==512||shadowMapSize==1024)&&post.valid();
    }
};
struct QualityProfile {int width,height;PreviewRenderOptions rendering;};
inline QualityProfile qualityProfile(PreviewQuality quality,float exposure=.85f,const PostEffects& effects={}){
    switch(quality){
        case PreviewQuality::Draft:return {320,240,{false,false,false,256,exposure,{}}};
        case PreviewQuality::High:return {960,720,{true,true,true,1024,exposure,effects}};
        case PreviewQuality::Ultra:return {960,720,{true,true,true,1024,exposure,effects,true}};
        default:return {640,480,{true,true,true,1024,exposure,effects}};
    }
}
struct PreviewDiagnostics {
    int width=0,height=0;
    double renderMilliseconds=0;
    std::size_t triangles=0,entities=0;
    bool shadowsRendered=false,cacheHit=false;
    std::uint64_t revision=0;
    bool postApplied=false,hdrTarget=false,directOpenGl=false;
    int ultraScale=0;
    bool ambientOcclusionApplied=false;
};
}
