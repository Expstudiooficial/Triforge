#pragma once
#include "triforge/preview_quality.hpp"
#include "triforge/adaptive_quality.hpp"
namespace triforge::editor {
// Adapter for the shared, renderer-independent runtime budget controller.
// Every tier retains PBR; reduced tiers scale resolution/shadows and optional
// post effects without mutating authored scene or user-selected post settings.
inline QualityProfile adaptivePreviewProfile(const runtime::AdaptiveQuality& budget,float exposure,const PostEffects& desired){
    auto plan=budget.plan(960,720);
    auto effects=desired;
    if(!plan.shadows)effects={};
    else{effects.bloom&=plan.allowBloom;effects.fxaa&=plan.allowFxaa;}
    return {plan.width,plan.height,{true,plan.shadows,true,plan.shadowMapSize,exposure,effects}};
}
}
