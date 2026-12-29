#include "triforge/adaptive_quality.hpp"
#include <iostream>
#include <limits>
#include <stdexcept>
using namespace triforge::runtime;
#define CHECK(x) do{if(!(x))throw std::runtime_error(std::string("failed: ")+#x);}while(false)
int main(){
    try{
        AdaptiveQuality q;std::uint64_t frame=0;
        auto observe=[&](double ms,bool rendered=true){return q.observe({++frame,ms,rendered});};
        CHECK(q.stats().tier==QualityTier::Balanced&&q.plan(960,720).width==640);
        for(int i=0;i<200;++i){CHECK(!observe(5,false));}CHECK(q.stats().accepted==0&&q.stats().ignored==200);
        CHECK(!observe(std::numeric_limits<double>::quiet_NaN()));CHECK(!observe(0));
        CHECK(!observe(80));CHECK(!q.observe({frame,80,true}));CHECK(!observe(80));CHECK(!observe(80));CHECK(observe(80));
        CHECK(q.stats().tier==QualityTier::Low&&q.stats().transitions==1&&q.stats().cooldownRemaining==8);
        for(int i=0;i<8;++i){CHECK(!observe(80));}CHECK(q.stats().tier==QualityTier::Low);
        for(int i=0;i<4;++i){observe(80);}CHECK(q.stats().tier==QualityTier::Economy&&q.plan(960,720).width==320);
        for(int i=0;i<100;++i){observe(80);}CHECK(q.stats().tier==QualityTier::Economy);
        q.reset();frame=0;
        for(int i=0;i<23;++i){CHECK(!observe(10));}CHECK(observe(10)&&q.stats().tier==QualityTier::High);
        for(int i=0;i<8;++i){CHECK(!observe(10));}for(int i=0;i<23;++i){CHECK(!observe(10));}CHECK(observe(10)&&q.stats().tier==QualityTier::Ultra);
        for(int i=0;i<100;++i){observe(10);}CHECK(q.stats().tier==QualityTier::Ultra&&q.plan(960,720).width==960);
        q.reset();frame=0;for(int i=0;i<100;++i){observe(i%2?32:34);}CHECK(q.stats().transitions==0);
        auto mobile=qualityPlan(QualityTier::Low,1920,1080);CHECK(mobile.width==960&&mobile.height==540&&mobile.shadowMapSize==256);
        CHECK(qualityPlan(QualityTier::Economy,1,1).width==1);
        BudgetConfig bound;bound.minimum=QualityTier::Low;bound.maximum=QualityTier::Balanced;bound.initial=QualityTier::Ultra;
        AdaptiveQuality limited(bound);CHECK(limited.stats().tier==QualityTier::Balanced);
        for(std::uint64_t i=1;i<200;++i){limited.observe({i,100,true});}CHECK(limited.stats().tier==QualityTier::Low);
        std::cout<<"PASS adaptive budget: cached/duplicate/invalid ignored, fast downgrade slow upgrade, cooldown/hysteresis, bounded tier and aspect scaling\n";
        return 0;
    }catch(const std::exception& e){std::cerr<<e.what()<<"\n";return 1;}
}
