#pragma once
#include <cstddef>
#include <limits>

namespace CombatMath {
enum class Error { None, InvalidInput, DegenerateRange, CurveUnavailable, InvalidCurve, UnsupportedInterpolation, NonfiniteResult, IncompleteEffectList, UnknownCondition, UnsupportedOperation };
constexpr float unknown = std::numeric_limits<float>::quiet_NaN();
struct Scalar { Error error=Error::InvalidInput; float value=unknown; explicit operator bool() const noexcept {return error==Error::None;} };

struct InstanceRanges { float min=unknown,max=unknown; };
struct EffectiveRanges { float min=unknown,max=unknown; };
struct RangeResult { Error error=Error::InvalidInput; EffectiveRanges ranges{}; explicit operator bool() const noexcept {return error==Error::None;} };
RangeResult applyEp141(InstanceRanges,float observedMultiplier) noexcept;
struct Segment { float from,to,width; unsigned interpolation; };
struct CurveView { const Segment* segments=nullptr; std::size_t count=0; float extent=unknown; bool repeat=false; };

Scalar curveValue(CurveView,float input) noexcept;
enum class CurveUse { Disabled, Enabled };
struct Retention {
    Error error=Error::InvalidInput;
    float value=unknown,linear=unknown,curve=unknown,normalizedDistance=unknown;
    explicit operator bool() const noexcept {return error==Error::None;}
};

Retention retention(EffectiveRanges,float distance,float outOfRangeMultiplier,CurveUse,const CurveView* observedCurve=nullptr) noexcept;
const char* reason(Error) noexcept;
}
