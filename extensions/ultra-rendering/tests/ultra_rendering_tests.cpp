#include "triforge/ultra_rendering.hpp"
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <limits>
#include <string>

using namespace triforge::runtime;
using namespace engine;
namespace {
int checks = 0;
void check(bool value, const char* message) {
    ++checks;
    if (!value) {
        std::cerr << "FAIL: " << message << '\n';
        std::exit(1);
    }
}
float meanAbsError(const Image& a, const Image& b) {
    double sum = 0;
    for (std::size_t i = 0; i < a.pixels.size(); ++i) {
        const auto d = a.pixels[i] - b.pixels[i];
        sum += std::abs(d.x) + std::abs(d.y) + std::abs(d.z);
    }
    return static_cast<float>(sum / (3.0 * a.pixels.size()));
}
void budgetTests() {
    const auto desktop = planUltra(1920,1080,UltraLimits::desktop());
    check(desktop.valid && desktop.scale == 2 && desktop.renderWidth == 3840 &&
          desktop.renderHeight == 2160 && desktop.renderPixels == 8'294'400, "desktop 1080p 4 samples");
    const auto mobile = planUltra(1280,720,UltraLimits::mobile());
    check(mobile.valid && mobile.scale == 2 && mobile.renderPixels == 3'686'400, "mobile 720p 4 samples");
    const auto fallback = planUltra(1920,1080,UltraLimits::mobile());
    check(fallback.valid && fallback.scale == 1 && fallback.reduced() && fallback.fxaaFallback(), "mobile 1080p honest fallback");
    auto large = UltraLimits::desktop(); large.requestedScale = 4;
    check(planUltra(1200,800,large).scale == 2, "oversize request reduces integral scale");
    check(!planUltra(-1,720).valid && !planUltra(0,0).valid &&
          !planUltra(std::numeric_limits<int>::max(),720).valid, "reject invalid dimensions");
    auto tiny = UltraLimits::desktop(); tiny.maxRenderPixels = 3;
    check(!planUltra(2,2,tiny).valid, "reject impossible output budget");
    auto manual = UltraLimits::desktop(); manual.requestedScale = 999;
    check(planUltra(80,60,manual).scale == 4, "clamp requested scale");
    RenderSettings input; input.exposure=1.25f; input.saturation=.7f; input.bloomIntensity=.3f;
    const auto style=ultraSettings(desktop,input);
    check(style.shading==ShadingModel::Pbr && style.shadows && style.bloom && !style.fxaa &&
          style.proceduralSky && style.lodDistanceScale>=2 && style.shadowMapSize==2048, "Ultra features");
    check(style.exposure==input.exposure && style.saturation==input.saturation &&
          style.bloomIntensity==input.bloomIntensity, "preserve authored grading");
    check(ultraSettings(fallback).fxaa, "fallback enables FXAA");
}
void resolveTests() {
    const auto p=planUltra(1,1);
    Image src(2,2);
    src.at(0,0)=src.at(1,1)={1,0,1};
    src.at(1,0)=src.at(0,1)={0,1,1};
    Image out;
    check(resolveUltra(src,p,out), "resolve valid frame");
    check(out.width==1 && out.height==1 && std::abs(out.at(0,0).x-0.72974f)<0.0001f &&
          std::abs(out.at(0,0).y-0.72974f)<0.0001f && out.at(0,0).z==1, "gamma-aware area average");
    auto bad=p; bad.renderPixels=9;
    check(!resolveUltra(src,bad,out) && out.width==1 && out.at(0,0).z==1, "reject inconsistent plan without changing output");
    src.pixels.pop_back();
    check(!resolveUltra(src,p,out), "reject malformed source image");
    auto constant=Image(2,2); for(auto& c:constant.pixels)c={.223f,.48f,.9f};
    check(resolveUltra(constant,p,out) && meanAbsError(out, Image(1,1))>0, "resolve constant field");
    check((out.at(0,0)-constant.at(0,0)).length()<1e-6f, "constant field is preserved");
    constant.at(0,0).x=std::numeric_limits<float>::quiet_NaN();
    check(resolveUltra(constant,p,out) && std::isfinite(out.at(0,0).x), "nonfinite sample cannot poison composite");
}

void buildScene(Scene& scene, Entity& camera) {
    auto& reg=scene.registry();
    camera=scene.createEntity({0,2.2f,6});
    reg.add<Camera>(camera,Camera{49,.1f,60,{0,0.8f,0}});
    auto light=scene.createEntity();
    reg.add<DirectionalLight>(light,DirectionalLight{{-.3f,-1,-.4f},{1,.9f,.8f},2.4f});
    auto plane=scene.createEntity({0,-.05f,0});
    MeshRenderer floorMat; floorMat.meshId=scene.addMesh(makePlane(12)); floorMat.baseColor={.05f,.06f,.075f};
    reg.add<MeshRenderer>(plane,floorMat);
    const int cube=scene.addMesh(makeCube(1));
    for (int i=0;i<4;++i) {
        auto e=scene.createEntity({-1.6f+i*1.05f,.7f+float(i%2)*.2f,-.5f+i*.12f});
        MeshRenderer mat; mat.meshId=cube; mat.baseColor={.12f+.2f*i,.12f,.35f}; mat.roughness=.12f+.18f*i;
        mat.metallic=.6f; mat.emissive={.1f+.2f*i,.25f,.6f}; mat.emissiveIntensity=.1f;
        reg.add<MeshRenderer>(e,mat);
        auto* t=reg.get<Transform>(e);
        t->rotation=Quaternion::axisAngle({0,1,0},radians(float(i*12+20)))*
                    Quaternion::axisAngle({0,0,1},radians(float(i*7+15)));
        t->scale={.7f,.7f+float(i)*.15f,.7f};
    }
    auto sphere=scene.createEntity({0,.45f,1.3f});
    MeshRenderer ball; ball.meshId=scene.addMesh(makeSphere(.45f,48,32)); ball.baseColor={.9f,.7f,.08f};
    ball.metallic=.8f; ball.roughness=.12f;
    reg.add<MeshRenderer>(sphere,ball);
}

void realRenderTest(const char* exportDir) {
    Scene scene;
    Entity camera;
    buildScene(scene,camera);
    constexpr int w=160,h=106;
    const auto plan=planUltra(w,h);
    // Compare identical lighting, geometry and post parameters, isolating
    // spatial samples. Bloom is disabled for this comparison because v0.9
    // uses a blur radius measured in internal-target pixels.
    auto settings=ultraSettings(plan);
    settings.bloom=false;
    settings.fxaa=false;
    SoftwareRenderer renderer;
    RenderStats baseStats;
    auto baseline=renderer.render(scene,camera,w,h,&baseStats,settings);
    auto high=renderer.render(scene,camera,w*2,h*2,nullptr,settings);
    Image ssaa; check(resolveUltra(high,plan,ssaa),"resolve real 2x frame");
    auto limits=UltraLimits::desktop(); limits.requestedScale=4; auto p4=planUltra(w,h,limits);
    auto referenceSource=renderer.render(scene,camera,w*4,h*4,nullptr,settings);
    Image reference; check(resolveUltra(referenceSource,p4,reference),"resolve real 4x reference");
    const auto baseError=meanAbsError(baseline,reference), ssaaError=meanAbsError(ssaa,reference);
    std::cout << "Actual v0.9 PBR scene error vs 4x render: 1x=" << baseError << " 2x=" << ssaaError
              << " reduction=" << (1-ssaaError/baseError)*100 << "%\n";
    check(ssaaError<baseError,"real scene error decreases vs offline 16-sample reference");
    check(baseStats.entitiesDrawn>=6 && baseStats.shadowMapRendered,"real mesh + shadow renderer executed");
    // Run the production wrapper with PBR + bloom and verify real stats.
    auto ultra=renderUltraSoftware(scene,camera,w,h);
    check(ultra.ok && ultra.plan.scale==2 && ultra.image.width==w && ultra.image.height==h &&
          ultra.image.pixels.size()==w*h && ultra.renderStats.postApplied && ultra.renderStats.hdrTarget &&
          ultra.renderStats.shadowMapRendered && ultra.renderStats.trianglesDrawn>0,"real full Ultra render");
    const auto repeated=renderUltraSoftware(scene,camera,w,h);
    check(repeated.ok && meanAbsError(ultra.image,repeated.image)==0,"deterministic full Ultra frame");
    check(scene.registry().entityCount()==8,"no entity changes");
    auto fallbackLimits=UltraLimits::desktop(); fallbackLimits.maxRenderPixels=w*h;
    auto fallback=renderUltraSoftware(scene,camera,w,h,{},fallbackLimits);
    check(fallback.ok && fallback.plan.scale==1 && fallback.plan.fxaaFallback() &&
          fallback.renderStats.postApplied,"real 1x FXAA fallback");
    check(!renderUltraSoftware(scene,camera,0,h).ok,"invalid render rejected");
    std::cout << "Actual full Ultra render: " << ultra.plan.renderWidth << 'x' << ultra.plan.renderHeight
              << " -> " << w << 'x' << h << ", render " << ultra.renderStats.milliseconds
              << "ms, resolve " << ultra.resolveMilliseconds << "ms, total " << ultra.totalMilliseconds
              << "ms; actual fallback total " << fallback.totalMilliseconds << "ms\n";
    if(exportDir) {
        const std::string base=std::string(exportDir)+"/";
        check(baseline.savePPM(base+"ultra-baseline.ppm") && ssaa.savePPM(base+"ultra-ssaa.ppm") &&
              reference.savePPM(base+"ultra-reference.ppm") && ultra.image.savePPM(base+"ultra-full.ppm"),
              "export actual reference images");
    }
}
}
int main(int argc, char** argv) {
    budgetTests(); resolveTests(); realRenderTest(argc>1 ? argv[1] : nullptr);
    std::cout << "PASS: " << checks << " Ultra checks\n";
}
