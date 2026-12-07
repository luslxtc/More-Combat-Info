#pragma once

#include "attack_trace.h"
#include <optional>

namespace AttackPrediction {
namespace query {
using namespace detail;

constexpr unsigned stateKeyword=0x0077B68Fu;

template<class QueryT>
std::optional<Truth> readStateOverride(QueryT& q,A actor) {
    constexpr A k0=Rva::r57a3640323e4;
    constexpr A k1=Rva::rff027bcf1769;
    constexpr A k2=Rva::rd7c063306852;
    const A vt=q.r.template get<A>(actor+0x48);
    need(q.image(vt)&&q.image(vt+0x10),Code::Context,"state keyword interface unavailable");
    const auto methods=q.r.template block<0x10>(vt+8);
    need(at<A>(methods.data(),0)==q.base+k0&&
         at<A>(methods.data(),8)==q.base+k1,
         Code::Context,"state keyword override method unavailable");
    const A overrides=q.extra(actor,0x0C);
    if(!overrides)return std::nullopt;
    need(ptr(overrides)&&q.r.template get<A>(overrides)==q.base+k2,
         Code::Context,"state extra-keyword identity mismatch");

    const auto header=q.r.template block<0x14>(overrides+8);
    const A rows=at<A>(header.data(),0);
    const auto count=at<unsigned>(header.data(),0x10);
    need(count<=256&&(!count||ptr(rows)),Code::Context,"state keyword override array invalid");

    for(unsigned first=0,last=count;first<last;){
        const unsigned middle=first+(last-first)/2;
        const auto row=q.r.template block<16>(rows+middle*16ULL);
        const A keyword=at<A>(row.data(),0);
        need(q.formType(keyword)==4,Code::Context,"state keyword override form invalid");
        const auto id=q.r.template get<unsigned>(keyword+0x20);
        if(id==stateKeyword)return row[8]?Truth::Rejected:Truth::Accepted;
        if(id<stateKeyword)first=middle+1;
        else last=middle;
    }
    return std::nullopt;
}

template<class QueryT>
bool hasStateKeyword(QueryT& q,A keyword) {
    return q.r.template get<unsigned>(keyword+0x20)==stateKeyword;
}
}
}
