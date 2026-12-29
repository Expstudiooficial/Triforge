#include "engine/Renderer.h"
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <limits>
#include <string>
#include <vector>
namespace {
using namespace engine;
int checks=0;
void check(bool v,const char* msg){++checks;if(!v){std::cerr<<"FAIL: "<<msg<<'\n';std::exit(1);}}
bool equal(const Image& a,const Image& b) {
    return a.width==b.width && a.height==b.height && a.pixels.size()==b.pixels.size() &&
        std::equal(a.pixels.begin(),a.pixels.end(),b.pixels.begin(),
            [](Vec3 p,Vec3 q){return p.x==q.x&&p.y==q.y&&p.z==q.z;});
}
float luminance(Vec3 c){return .2126f*c.x+.7152f*c.y+.0722f*c.z;}

struct SceneFixture {Scene scene; Entity camera=kInvalidEntity;};
SceneFixture makeFixture(bool withObjects) {
    SceneFixture f;
    auto& r=f.scene.registry();
    f.camera=f.scene.createEntity({4.3f,3.8f,6.6f});
    r.add<Camera>(f.camera,Camera{45,.1f,90,{0,.75f,0}});
    auto light=f.scene.createEntity();
    r.add<DirectionalLight>(light,DirectionalLight{{-.3f,-1,-.4f},{1,.95f,.9f},.0f});
    auto plane=f.scene.createEntity();
    MeshRenderer floorMat; floorMat.meshId=f.scene.addMesh(makePlane(12)); floorMat.baseColor={.72f,.7f,.68f};
    floorMat.roughness=1;
    r.add<MeshRenderer>(plane,floorMat);
    if(!withObjects)return f;
    const auto cube=f.scene.addMesh(makeCube(1));
    auto addBox=[&](Vec3 pos,Vec3 scale,Vec3 color){
        auto e=f.scene.createEntity(pos);
        r.get<Transform>(e)->scale=scale;
        MeshRenderer m; m.meshId=cube; m.baseColor=color; m.roughness=1;
        r.add<MeshRenderer>(e,m);
        return e;
    };
    addBox({0,1.05f,-1.2f},{3.5f,2.1f,.2f},{.72f,.7f,.68f});
    addBox({-1.65f,1.05f,.1f},{.2f,2.1f,2.7f},{.72f,.7f,.68f});
    addBox({.35f,.48f,.05f},{.85f,.96f,.85f},{.72f,.7f,.68f});
    auto sphere=f.scene.createEntity({-.55f,.46f,.65f});
    MeshRenderer ball;ball.meshId=f.scene.addMesh(makeSphere(.46f,48,32));ball.baseColor={.66f,.69f,.72f};
    ball.roughness=.8f;
    r.add<MeshRenderer>(sphere,ball);
    // Metallic black + pure emission: its ambient contribution is exactly
    // zero; the AO must not attenuate this material's emitted radiance.
    const auto emitter=addBox({1.0f,.15f,.8f},{.35f,.3f,.35f},{0,0,0});
    auto* mr=r.get<MeshRenderer>(emitter);
    mr->metallic=1.0f; mr->emissive={5,0,0};mr->emissiveIntensity=1;
    return f;
}

RenderSettings testSettings() {
    RenderSettings settings;settings.shadows=false;settings.proceduralSky=false;
    return settings;
}
#ifndef TRIFORGE_PRISTINE
void samplerTests() {
    AmbientOcclusionSettings s;
    check(!s.supports(100,100),"off by default");
    s.enabled=true;
    check(s.supports(100,100)&&!s.supports(0,100)&&!s.supports(99999,99999),"dimension validation");
    auto small=s;small.maxPixels=10;
    check(!small.supports(100,100),"pixel budget");
    auto invalid=s;invalid.radius=std::numeric_limits<float>::quiet_NaN();
    check(!invalid.supports(100,100),"nonfinite radius rejected");
    invalid=s;invalid.samples=32;
    check(!invalid.supports(100,100),"unsupported tap count rejected");
    constexpr int n=31;
    const auto projection=Mat4::perspective(radians(60),1,.1f,100);
    auto ndc=[&](float d){auto c=projection*Vec4{0,0,-d,1};return c.z/c.w;};
    std::vector<float> depths(n*n,ndc(2));
    detail::AmbientOcclusionSampler flat(depths,n,n,projection,s);
    check(flat.valid()&&flat.occlusion(15,15,{0,0,1})==0,"coplanar flat surface unchanged");
    check(flat.occlusion(-1,15,{0,0,1})==0&&flat.occlusion(15,15,{})==0,"invalid sample neutral");
    // Surrounding samples are in front of the center, inside world radius.
    std::fill(depths.begin(),depths.end(),ndc(1.7f));
    depths[15*n+15]=ndc(2);
    detail::AmbientOcclusionSampler cavity(depths,n,n,projection,s);
    const auto occ=cavity.occlusion(15,15,{0,0,1});
    check(occ>.12f&&occ<=.85f,"near concavity receives bounded occlusion");
    std::fill(depths.begin(),depths.end(),ndc(.5f));depths[15*n+15]=ndc(2);
    check(cavity.occlusion(15,15,{0,0,1})==0,"out-of-radius depth discontinuity ignored");
    std::fill(depths.begin(),depths.end(),std::numeric_limits<float>::infinity());
    depths[15*n+15]=ndc(2);
    check(cavity.occlusion(15,15,{0,0,1})==0,"background cannot occlude");
    check(cavity.occlusion(0,0,{0,0,1})==0,"invalid center neutral");
    detail::AmbientOcclusionSampler malformed(std::span<const float>(depths.data(),2),n,n,projection,s);
    check(!malformed.valid()&&malformed.occlusion(15,15,{0,0,1})==0,"malformed depth buffer rejected");
}
void actualTests(const char* exportDir) {
    constexpr int w=360,h=260;
    auto fixture=makeFixture(true);
    SoftwareRenderer renderer;
    const auto settings=testSettings();
    RenderStats baseStats,aoStats;
    const auto baseline=renderer.render(fixture.scene,fixture.camera,w,h,&baseStats,settings);
    auto withAO=settings;withAO.ambientOcclusion.enabled=true;withAO.ambientOcclusion.radius=.8f;
    const auto ambient=renderer.render(fixture.scene,fixture.camera,w,h,&aoStats,withAO);
    check(!baseStats.ambientOcclusionApplied&&baseStats.ambientOccludedPixels==0,"disabled renderer path");
    check(aoStats.ambientOcclusionApplied&&aoStats.ambientOccludedPixels>100,"actual AO computed on scene geometry");
    check(!aoStats.postApplied&&!aoStats.hdrTarget,"AO-only tone mapping distinct from post-chain accounting");
    check(baseStats.entitiesDrawn==aoStats.entitiesDrawn&&baseStats.trianglesDrawn==aoStats.trianglesDrawn,"same geometry");
    check(equal(ambient,renderer.render(fixture.scene,fixture.camera,w,h,nullptr,withAO)),"deterministic AO");
    std::size_t changed=0, brighter=0, darkened=0, emissive=0, emissiveChanged=0;
    double mean=0;float maxDrop=0;
    Image difference(w,h);
    for(std::size_t i=0;i<baseline.pixels.size();++i) {
        const auto color=baseline.pixels[i],after=ambient.pixels[i];
        const float delta=luminance(color)-luminance(after);
        if(std::abs(delta)>1e-6f)++changed;
        if(delta>1e-5f){++darkened;mean+=delta;maxDrop=std::max(maxDrop,delta);}
        if(delta < -1e-5f)++brighter;
        if(color.x>.9f&&color.y<.01f&&color.z<.01f){++emissive;if((color-after).length()>1e-6f)++emissiveChanged;}
        const float v=std::clamp(delta*7.0f,0.0f,1.0f);
        difference.pixels[i]={v,v,v};
    }
    check(changed>100&&darkened>100&&brighter==0&&maxDrop>.01f,"contact regions selectively darker, no brightening");
    check(equal(Image(0,0),Image(0,0)),"empty images compare safely");
    check(emissive>10&&emissiveChanged==0,"pure emission remains unchanged");
    check((baseline.at(1,1)-ambient.at(1,1)).length()==0,"sky remains exactly unchanged");
    auto flat=makeFixture(false);
    const auto planeBase=renderer.render(flat.scene,flat.camera,w,h,nullptr,settings);
    RenderStats flatStats;
    const auto planeAO=renderer.render(flat.scene,flat.camera,w,h,&flatStats,withAO);
    check(flatStats.ambientOcclusionApplied&&flatStats.ambientOccludedPixels==0&&equal(planeBase,planeAO),
          "flat plane with no contact geometry is bit-identical");
    auto cap=withAO;cap.ambientOcclusion.maxPixels=100;
    RenderStats capStats;
    const auto capResult=renderer.render(fixture.scene,fixture.camera,w,h,&capStats,cap);
    check(!capStats.ambientOcclusionApplied&&equal(capResult,baseline),"budget fallback bit-identical");
    auto lambert=withAO;lambert.shading=ShadingModel::Lambert;RenderStats lambertStats;
    const auto lambertAO=renderer.render(fixture.scene,fixture.camera,w,h,&lambertStats,lambert);
    lambert.ambientOcclusion.enabled=false;
    check(!lambertStats.ambientOcclusionApplied&&equal(lambertAO,renderer.render(fixture.scene,fixture.camera,w,h,nullptr,lambert)),
          "Lambert unsupported feature is neutral");
    auto low=withAO;low.ambientOcclusion.samples=8;RenderStats lowStats;
    const auto lowFrame=renderer.render(fixture.scene,fixture.camera,w,h,&lowStats,low);
    check(lowStats.ambientOcclusionApplied&&lowStats.ambientOccludedPixels>100&&!equal(lowFrame,ambient),"real 8-tap profile");
    auto post=withAO;post.bloom=true;RenderStats postStats;
    const auto postFrame=renderer.render(fixture.scene,fixture.camera,w,h,&postStats,post);
    check(postStats.ambientOcclusionApplied&&postStats.postApplied&&postStats.hdrTarget&&postFrame.width==w,
          "AO compatible with HDR bloom");
    std::cout<<"Actual "<<w<<"x"<<h<<" v0.9 frame: occluded="<<aoStats.ambientOccludedPixels
             <<" changed="<<changed<<" darkened="<<darkened<<" brighter="<<brighter
             <<" max luminance drop="<<maxDrop<<" mean drop among darkened="<<(mean/darkened)
             <<" emissive unchanged="<<emissive<<"\n";
    std::cout<<"Off "<<baseStats.milliseconds<<" ms; 16-tap "<<aoStats.milliseconds
             <<" ms (AO pass "<<aoStats.ambientOcclusionMilliseconds<<" ms); 8-tap "<<lowStats.milliseconds
             <<" ms (AO pass "<<lowStats.ambientOcclusionMilliseconds<<" ms)\n";
    if(exportDir) {
        const std::string p=std::string(exportDir)+"/";
        check(baseline.savePPM(p+"ao-baseline.ppm")&&ambient.savePPM(p+"ao-enabled.ppm")&&
              difference.savePPM(p+"ao-difference.ppm")&&lowFrame.savePPM(p+"ao-economy.ppm"),
              "save actual render fixtures");
    }
}
#endif
}
int main(int argc,char** argv){
#ifdef TRIFORGE_PRISTINE
    if(argc<2)return 2;
    auto fixture=makeFixture(true);
    auto frame=SoftwareRenderer{}.render(fixture.scene,fixture.camera,360,260,nullptr,testSettings());
    return frame.savePPM(argv[1])?0:1;
#else
    samplerTests();actualTests(argc>1?argv[1]:nullptr);
    std::cout<<"PASS: "<<checks<<" ambient occlusion checks\n";
#endif
}
