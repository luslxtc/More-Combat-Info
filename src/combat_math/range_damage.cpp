#include "range_damage.h"
#include <algorithm>
#include <cmath>

namespace CombatMath {
namespace {bool finite(float x) noexcept {return std::isfinite(x);} }
const char* reason(Error e) noexcept {
    switch(e){case Error::None:return "valid";case Error::InvalidInput:return "invalid input";case Error::DegenerateRange:return "max range must exceed min range";
    case Error::CurveUnavailable:return "enabled curve unavailable";case Error::InvalidCurve:return "invalid compiled curve";case Error::UnsupportedInterpolation:return "unsupported interpolation";case Error::NonfiniteResult:return "nonfinite intermediate/result";
    case Error::IncompleteEffectList:return "complete ordered effect list unavailable";case Error::UnknownCondition:return "effect condition not evaluated";case Error::UnsupportedOperation:return "unsupported native effect operation";}return "unknown error";
}
RangeResult applyEp141(InstanceRanges raw,float multiplier) noexcept {
    RangeResult out{};
    if(!finite(raw.min)||!finite(raw.max)||!finite(multiplier)||raw.min<0||raw.max<0||multiplier<0)return out;
    out.ranges={raw.min*multiplier,raw.max*multiplier};
    out.error=finite(out.ranges.min)&&finite(out.ranges.max)?Error::None:Error::NonfiniteResult;return out;
}
Scalar curveValue(CurveView curve,float x) noexcept {
    if(!finite(x))return {};
    if(!curve.segments||!curve.count||curve.count>256||!finite(curve.extent)||curve.extent<=0)return {Error::InvalidCurve};
    float sum=0;
    for(std::size_t i=0;i<curve.count;++i){const auto& s=curve.segments[i];
        if(!finite(s.from)||!finite(s.to)||!finite(s.width)||s.width<=0)return {Error::InvalidCurve};
        if(s.interpolation>2)return {Error::UnsupportedInterpolation};
        sum+=s.width;if(!finite(sum))return {Error::InvalidCurve};
    }

    if(sum!=curve.extent)return {Error::InvalidCurve};
    if(!curve.repeat)x=std::max(0.0f,std::min(x,curve.extent));
    else if(x>curve.extent)x=std::fmod(x,curve.extent);
    else if(x<0)x=curve.extent-std::fmod(-x,curve.extent);
    float previous=0,end=0;
    for(std::size_t i=0;i<curve.count;++i){const auto& s=curve.segments[i];previous=end;end+=s.width;if(end<x)continue;
        const float inverse=1.0f/s.width;const float local=x-previous;const float t=local*inverse;
        if(!finite(t))return {Error::NonfiniteResult};
        float y=s.from;
        if(s.interpolation==1)y=t<1?s.from:s.to;
        if(s.interpolation==2){const float left=(1.0f-t)*s.from;const float right=t*s.to;y=left+right;}
        return finite(y)?Scalar{Error::None,y}:Scalar{Error::NonfiniteResult};
    }return {Error::InvalidCurve};
}
Retention retention(EffectiveRanges ranges,float distance,float outside,CurveUse use,const CurveView* curve) noexcept {
    Retention out{};
    if(!finite(ranges.min)||!finite(ranges.max)||!finite(distance)||!finite(outside)||ranges.min<0||ranges.max<0||distance<0||outside<0)return out;

    if(use==CurveUse::Enabled&&ranges.max<=ranges.min){out.error=Error::DegenerateRange;return out;}
    float remaining=1;
    if(distance>ranges.min){if(distance>=ranges.max)remaining=0;else remaining=(ranges.max-distance)/(ranges.max-ranges.min);}
    const float difference=1.0f-outside;out.linear=difference*remaining;out.linear+=outside;out.curve=1;
    if(!finite(out.linear)){out.error=Error::NonfiniteResult;return out;}
    if(use==CurveUse::Enabled){
        if(!curve){out.error=Error::CurveUnavailable;return out;}
        out.normalizedDistance=(distance-ranges.min)/(ranges.max-ranges.min);
        if(!finite(out.normalizedDistance)){out.error=Error::NonfiniteResult;return out;}
        const auto evaluated=curveValue(*curve,out.normalizedDistance);if(!evaluated){out.error=evaluated.error;return out;}out.curve=evaluated.value;
    }
    out.value=out.linear*out.curve;out.error=finite(out.value)?Error::None:Error::NonfiniteResult;return out;
}
}
