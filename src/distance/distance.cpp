#include "distance.h"
#include "../generated/runtime_rvas.generated.h"
#include <algorithm>
#include <cmath>
#include <cstring>

namespace Distance {
namespace {
template<class T> T at(const unsigned char* b,std::size_t offset) noexcept { T value{};std::memcpy(&value,b+offset,sizeof(value));return value; }
bool pointer(Address p) noexcept {return !(p&7)&&ReadOnly::range(p,8);}
struct Reads {
    const ReadOnly::Reader& source;Snapshot& result;
    bool bytes(Address p,void* out,std::size_t n) noexcept {
        if(!ReadOnly::range(p,n)||n>65536||result.readCalls>=512||n>131072-result.readBytes){result.error=487;return false;}
        ++result.readCalls;result.readBytes+=static_cast<std::uint32_t>(n);
        const auto r=source.read(p,out,n);if(r.error||r.bytes!=n){result.error=r.error?r.error:299;return false;}return true;
    }
    template<class T> bool get(Address p,T& out) noexcept {T v{};if(!bytes(p,&v,sizeof(v)))return false;out=v;return true;}
};
bool actorHeader(Reads& r,Address p,Address& vt,std::uint32_t& id,std::uint8_t& type) noexcept {
    std::array<unsigned char,0x28> b{};if(!pointer(p)||!r.bytes(p,b.data(),b.size()))return false;
    vt=at<Address>(b.data(),0);id=at<std::uint32_t>(b.data(),0x20);type=b[0x26];return id!=0;
}
bool player(Reads& r,Address base,Address& out,std::uint32_t* formId=nullptr) noexcept {
    Address m=0,head=0,node=0;std::uint32_t key=0;
    if(!r.get(base+Rva::rc0817ea85172,m)||!pointer(m)||!r.get(m+0x68,head)||!pointer(head)||!r.get(m+0x78,key)||!key||!r.get(head+8,node))return false;
    for(unsigned i=0;i<64&&node!=head;++i){
        std::array<unsigned char,0x30> b{};if(!pointer(node)||!r.bytes(node,b.data(),b.size())||b[0x19])return false;
        const auto k=at<std::uint32_t>(b.data(),0x20);
        if(k==key){out=at<Address>(b.data(),0x28);Address vt=0;std::uint32_t id=0;std::uint8_t type=0;
            const bool matched=actorHeader(r,out,vt,id,type)&&vt==base+Rva::rf3d2bc2b77ef&&id==key&&type==0xB9;
            if(matched&&formId)*formId=id;return matched;}
        node=at<Address>(b.data(),key<k?0:0x10);
    }return false;
}
bool scale(Reads& r,Address object,float& value) noexcept {
    Address a=0,b=0;std::array<unsigned char,0x34> cache{};
    if(!r.get(object+0x748,a)||!pointer(a)||!r.get(a+0xC8,b)||!pointer(b)||!r.bytes(b,cache.data(),cache.size()))return false;

    if(!(at<std::uint32_t>(cache.data(),0x30)&2))return false;value=at<float>(cache.data(),8);
    return std::isfinite(value)&&value>=0&&value<=1000000;
}
void vats(Reads& r,Address base,Address p,Snapshot& out,bool calculateDistance) noexcept {
    Address ui=0;if(!r.get(base+Rva::r257dbd739e6f,ui)||!pointer(ui)){out.vats=Status::NoTarget;return;}
    Address key=0;if(!r.get(base+Rva::r79fa241bf93c,key)||!pointer(key)){out.vats=Status::NoTarget;return;}
    std::array<unsigned char,0x48> map{},again{};if(!r.bytes(ui+0x1D0,map.data(),map.size())){out.vats=Status::ReadFailed;return;}
    const auto slots=at<Address>(map.data(),0x40),entries=at<Address>(map.data(),0x38);
    if(!slots){out.vats=Status::NoTarget;return;}
    if(slots>1024||!pointer(entries)){out.vats=Status::InvalidLayout;return;}
    std::array<unsigned char,1024*0x38> table{};if(!r.bytes(entries,table.data(),static_cast<std::size_t>(slots)*0x38)){out.vats=Status::ReadFailed;return;}
    Address menu=0;
    for(std::size_t i=0;i<slots;++i){const auto* b=table.data()+i*0x38;
        if(at<std::uint32_t>(b,0x30)==0xFFFFFFFF)continue;
        if(at<Address>(b,0)!=key)continue;
        const Address candidate=at<Address>(b,8);
        if(menu){out.vats=Status::InvalidLayout;return;}menu=candidate;
    }
    if(!r.bytes(ui+0x1D0,again.data(),again.size())||map!=again){out.vats=Status::Changed;return;}
    if(!pointer(menu)){out.vats=Status::NoTarget;return;}
    Address vt=0,v=0;std::uint32_t flags=0;
    if(!r.get(menu,vt)||vt!=base+Rva::ree113fe93c82||!r.get(menu+0x70,flags)){out.vats=Status::InvalidLayout;return;}
    if(!(flags&0x80)){out.vats=Status::NoTarget;return;}
    if(!r.get(menu+0xB0,v)||!pointer(v)||!r.get(v,vt)||vt!=base+Rva::r2b5403668714){out.vats=Status::InvalidLayout;return;}
    struct Selection {Address targets,indices;std::uint32_t count,index;};Selection selected{};
    if(!r.get(v+0x140,selected.targets)||!r.get(v+0x158,selected.indices)||!r.get(v+0x168,selected.count)||!r.get(v+HudLayout::hf688c938f13b,selected.index)){out.vats=Status::ReadFailed;return;}
    if(selected.index>=selected.count){out.vats=Status::NoTarget;return;}
    if(selected.count>4096||!pointer(selected.targets)||!pointer(selected.indices)){out.vats=Status::InvalidLayout;return;}
    std::uint32_t slot=0;Address target=0;
    if(!r.get(selected.indices+selected.index*8ULL,slot)||slot>=4096||!r.get(selected.targets+slot*8ULL,target)||!pointer(target)){out.vats=Status::NoTarget;return;}
    Address tv=0;std::uint32_t id=0;std::uint8_t type=0;
    if(!actorHeader(r,target,tv,id,type)||tv<base||tv>=base+imageSize){out.vats=Status::InvalidLayout;return;}
    std::array<float,3> a{},b{};if(!r.bytes(p+0x70,a.data(),sizeof(a))||!r.bytes(target+0x70,b.data(),sizeof(b))){out.vats=Status::ReadFailed;return;}
    std::array<float,3> delta{};for(unsigned i=0;i<3;++i){if(!std::isfinite(a[i])||!std::isfinite(b[i])||std::fabs(a[i])>1e8f||std::fabs(b[i])>1e8f){out.vats=Status::InvalidLayout;return;}delta[i]=a[i]-b[i];}

    const float sum=(delta[0]*delta[0]+delta[2]*delta[2])+delta[1]*delta[1];
    auto& result=out.locked;result.object=v;result.target=target;result.player=p;result.playerPosition=a;result.targetPosition=b;result.formId=id;result.rawDistance=std::sqrt(sum);
    result.actorTarget=type==0x55||type==0xB9;
    result.selectionIndex=selected.index;result.selectionSlot=slot;result.targetList=selected.targets;result.indexList=selected.indices;
    result.menu=menu;result.ui=ui;

    std::uint32_t index2=0,slot2=0,id2=0,count2=0,flags2=0;Address menu2=0,target2=0,targets2=0,indices2=0,ui2=0;
    if(!r.get(v+0x140,targets2)||targets2!=selected.targets||!r.get(v+0x158,indices2)||indices2!=selected.indices||!r.get(v+0x168,count2)||count2!=selected.count||
       !r.get(v+HudLayout::hf688c938f13b,index2)||index2!=selected.index||!r.get(selected.indices+index2*8ULL,slot2)||slot2!=slot||!r.get(selected.targets+slot2*8ULL,target2)||target2!=target||
       !r.get(menu+0xB0,menu2)||menu2!=v||!r.get(menu+0x70,flags2)||!(flags2&0x80)||!r.get(base+Rva::r257dbd739e6f,ui2)||ui2!=ui||!r.get(target+0x20,id2)||id2!=id){out.vats=Status::Changed;return;}
    result.identityValid=true;
    if(!calculateDistance){out.vats=Status::Ready;return;}

    Address name=0;char text[21]{};std::uint8_t alternate=0;
    if(!r.get(base+Rva::ra356611d0dc7,alternate)||alternate>1||!r.get(base+Rva::rb738da554a57,name)||!r.bytes(name,text,sizeof(text))||std::memcmp(text,"bAlternateVATSEnable",sizeof(text))){out.vats=Status::InvalidLayout;return;}
    result.alternate=alternate!=0;const bool actor=result.actorTarget;
    if(result.alternate&&(!scale(r,p,result.playerScale)||(actor&&!scale(r,target,result.targetScale)))){out.vats=Status::ScaleUnavailable;return;}
    if(!effective(result.rawDistance,result.alternate,result.playerScale,result.targetScale,actor,result.effectiveDistance)){out.vats=Status::InvalidLayout;return;}
    if(!r.get(v+0x140,targets2)||targets2!=selected.targets||!r.get(v+0x158,indices2)||indices2!=selected.indices||!r.get(v+0x168,count2)||count2!=selected.count||
       !r.get(v+HudLayout::hf688c938f13b,index2)||index2!=selected.index||!r.get(selected.indices+index2*8ULL,slot2)||slot2!=slot||!r.get(selected.targets+slot2*8ULL,target2)||target2!=target||
       !r.get(menu+0xB0,menu2)||menu2!=v||!r.get(menu+0x70,flags2)||!(flags2&0x80)||!r.get(base+Rva::r257dbd739e6f,ui2)||ui2!=ui||!r.get(target+0x20,id2)||id2!=id){result.identityValid=false;out.vats=Status::Changed;return;}
    out.vats=Status::Ready;
}
}
bool effective(float raw,bool alternate,float p,float t,bool actor,float& out) noexcept {
    if(!std::isfinite(raw)||raw<0||!std::isfinite(p)||p<0||!std::isfinite(t)||t<0)return false;
    if(alternate){raw=std::max(0.0f,raw-p);if(actor)raw=std::max(0.0f,raw-t);}out=std::max(1.0f,raw);return std::isfinite(out);
}
Snapshot sample(const ReadOnly::Reader& reader,Address base,Settings settings) noexcept {
    Snapshot out{};
    out.vats=settings.vats?Status::NoTarget:Status::Disabled;
    Reads r{reader,out};
    if(!ReadOnly::range(base,imageSize)){
        out.vats=Status::UnsupportedImage;
        return out;
    }
    bool any=settings.vats||settings.retention||settings.attack;
    if(!any)return out;
    if(settings.retention)out.retention.status=DamageRetention::Status::NoTarget;
    Address p=0;
    if(!player(r,base,p,&out.playerFormId)){
        if(settings.vats)out.vats=Status::NoWorld;
        return out;
    }
    out.playerAddress=p;
    if(settings.vats||settings.retention||settings.attack)vats(r,base,p,out,settings.vats);
    if(settings.retention&&out.locked.identityValid){
        const auto& t=out.locked;
        out.retention=DamageRetention::sample(reader,base,{p,t.target,t.formId,t.actorTarget,t.playerPosition,t.targetPosition});
        std::uint32_t index=0,slot=0,id=0,flags=0;Address target=0,list=0,indices=0,object=0,ui=0;
        if(!r.get(t.object+0x140,list)||list!=t.targetList||!r.get(t.object+0x158,indices)||indices!=t.indexList||!r.get(t.object+HudLayout::hf688c938f13b,index)||index!=t.selectionIndex||
           !r.get(indices+index*8ULL,slot)||slot!=t.selectionSlot||!r.get(list+slot*8ULL,target)||target!=t.target||!r.get(target+0x20,id)||id!=t.formId||
           !r.get(t.menu+0x70,flags)||!(flags&0x80)||!r.get(t.menu+0xB0,object)||object!=t.object||!r.get(base+Rva::r257dbd739e6f,ui)||ui!=t.ui){out.retention.status=DamageRetention::Status::Changed;out.retention.value=CombatMath::unknown;}
    }
    if(!settings.vats)out.vats=Status::Disabled;
    Address finalPlayer=0;
    if(!player(r,base,finalPlayer)||finalPlayer!=p){
        out.playerAddress=0;out.locked.identityValid=false;
        if(settings.vats)out.vats=Status::Changed;
        if(settings.retention){out.retention.status=DamageRetention::Status::Changed;out.retention.value=CombatMath::unknown;}
    }
    return out;
}
const char* reason(Status s) noexcept {switch(s){case Status::Disabled:return "Disabled";case Status::Ready:return "Live";case Status::NoWorld:return "No world/player";case Status::NoTarget:return "No VATS lock";case Status::ReadFailed:return "Read unavailable";case Status::Changed:return "Updating";case Status::InvalidLayout:return "Identity/layout unavailable";case Status::ScaleUnavailable:return "Scale cache unavailable";case Status::UnsupportedImage:return "Unsupported game version";case Status::Starting:return "Connecting";case Status::Stopped:return "Stopped";}return "Unavailable";}
}
