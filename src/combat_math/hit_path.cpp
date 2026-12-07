#include "hit_path.h"
#include <algorithm>
#include <cmath>

namespace CombatMath {
Scalar referenceDistance(Position a,Position b) noexcept {
    if(!std::isfinite(a.x)||!std::isfinite(a.y)||!std::isfinite(a.z)||!std::isfinite(b.x)||!std::isfinite(b.y)||!std::isfinite(b.z))return {};
    const float x=b.x-a.x,y=b.y-a.y,z=b.z-a.z;
    const float squared=(x*x+z*z)+y*y;
    const float value=std::sqrt(squared);
    return std::isfinite(value)?Scalar{Error::None,value}:Scalar{Error::NonfiniteResult};
}
Scalar scaledHitDistance(float raw,float source,float target,bool actor) noexcept {
    if(!std::isfinite(raw)||!std::isfinite(source)||raw<0||source<0||(actor&&(!std::isfinite(target)||target<0)))return {};
    float value=std::max(0.0f,raw-source);
    if(actor)value=std::max(0.0f,value-target);
    return {Error::None,value};
}
}
