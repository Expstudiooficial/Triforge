#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>

namespace triforge::runtime {
enum class QualityTier : unsigned { Economy, Low, Balanced, High, Ultra };
struct BudgetConfig {
    // Measured frame-loop budget, not an asserted hardware GPU timer.
    double targetMilliseconds=1000./30.;
    QualityTier minimum=QualityTier::Economy,maximum=QualityTier::Ultra,initial=QualityTier::Balanced;
    unsigned downgradeSamples=4,upgradeSamples=24,cooldownSamples=8;
};
struct QualityPlan {
    int width=1,height=1,shadowMapSize=256;
    bool shadows=false,allowBloom=false,allowFxaa=false;
};
inline const char* qualityTierName(QualityTier t){
    switch(t){case QualityTier::Economy:return "Economy";case QualityTier::Low:return "Low";
        case QualityTier::Balanced:return "Balanced";case QualityTier::High:return "High";default:return "Ultra";}
}
inline QualityPlan qualityPlan(QualityTier tier,int maximumWidth,int maximumHeight){
    struct Level{int n,d,shadow;bool shadows,bloom,fxaa;};
    constexpr Level levels[]={{1,3,256,false,false,false},{1,2,256,true,false,false},{2,3,512,true,false,true},
                              {5,6,1024,true,true,true},{1,1,1024,true,true,true}};
    const auto& l=levels[std::min<unsigned>(static_cast<unsigned>(tier),4)];
    auto scaled=[&](int size){
        auto value=std::max(1,std::clamp(size,1,8192)*l.n/l.d);
        return value>=2?value-(value%2):1;
    };
    return {scaled(maximumWidth),scaled(maximumHeight),l.shadow,l.shadows,l.bloom,l.fxaa};
}
struct FrameSample {
    std::uint64_t frameId=0; // strictly increasing per source epoch
    double milliseconds=0;
    bool rendered=false; // cached/idle/failed frame must be false
};
struct BudgetStats {
    QualityTier tier=QualityTier::Balanced;
    double averageMilliseconds=0,targetMilliseconds=1000./30.;
    std::uint64_t accepted=0,ignored=0,transitions=0;
    unsigned cooldownRemaining=0;
};
class AdaptiveQuality {
public:
    explicit AdaptiveQuality(BudgetConfig config={}) : config_(normalize(config)){reset();}
    void reset(){stats_={};stats_.tier=config_.initial;stats_.targetMilliseconds=config_.targetMilliseconds;
        lastFrame_=0;over_=under_=0;hasAverage_=false;}
    const BudgetStats& stats() const{return stats_;}
    QualityPlan plan(int w,int h) const{return qualityPlan(stats_.tier,w,h);}
    // Returns true only when the quality tier changes.
    bool observe(FrameSample sample){
        if(!sample.rendered||!sample.frameId||sample.frameId<=lastFrame_||
           !std::isfinite(sample.milliseconds)||sample.milliseconds<=0){
            ++stats_.ignored;return false;
        }
        lastFrame_=sample.frameId;++stats_.accepted;
        auto ms=std::clamp(sample.milliseconds,.05,1000.);
        stats_.averageMilliseconds=hasAverage_?stats_.averageMilliseconds*.75+ms*.25:ms;
        hasAverage_=true;
        if(stats_.cooldownRemaining){--stats_.cooldownRemaining;over_=under_=0;return false;}
        const double target=config_.targetMilliseconds;
        if(ms>target*1.10&&stats_.averageMilliseconds>target*1.15){++over_;under_=0;}
        else if(ms<target*.74&&stats_.averageMilliseconds<target*.70){++under_;over_=0;}
        else {over_=under_=0;}
        unsigned t=static_cast<unsigned>(stats_.tier);
        if(over_>=config_.downgradeSamples){
            over_=under_=0;
            if(t>static_cast<unsigned>(config_.minimum)){change(t-1);return true;}
        }
        if(under_>=config_.upgradeSamples){
            over_=under_=0;
            if(t<static_cast<unsigned>(config_.maximum)){change(t+1);return true;}
        }
        return false;
    }
private:
    static BudgetConfig normalize(BudgetConfig c){
        if(!std::isfinite(c.targetMilliseconds))c.targetMilliseconds=1000./30.;
        c.targetMilliseconds=std::clamp(c.targetMilliseconds,5.,100.);
        const auto min=std::min<unsigned>(static_cast<unsigned>(c.minimum),4);
        const auto max=std::clamp<unsigned>(static_cast<unsigned>(c.maximum),min,4);
        c.minimum=static_cast<QualityTier>(min);c.maximum=static_cast<QualityTier>(max);
        c.initial=static_cast<QualityTier>(std::clamp<unsigned>(static_cast<unsigned>(c.initial),min,max));
        c.downgradeSamples=std::clamp(c.downgradeSamples,1u,120u);
        c.upgradeSamples=std::clamp(c.upgradeSamples,c.downgradeSamples,240u);
        c.cooldownSamples=std::min(c.cooldownSamples,240u);return c;
    }
    void change(unsigned t){
        stats_.tier=static_cast<QualityTier>(t);++stats_.transitions;stats_.cooldownRemaining=config_.cooldownSamples;
        // The last tier's cost is not a measurement of new tier.
        hasAverage_=false;stats_.averageMilliseconds=0;over_=under_=0;
    }
    BudgetConfig config_;BudgetStats stats_;
    std::uint64_t lastFrame_=0;unsigned over_=0,under_=0;bool hasAverage_=false;
};
}
