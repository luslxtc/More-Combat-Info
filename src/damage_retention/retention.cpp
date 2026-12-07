#include "retention.h"
#include "../distance/platform_layout.h"
#include "../combat_math/hit_path.h"
#include "../combat_math/perk_range.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <string>

namespace DamageRetention {
namespace {
using Bytes=unsigned char;
constexpr Address imageSize=HudLayout::imageSize;
template<class T> T field(const Bytes* b,std::size_t offset){T value{};std::memcpy(&value,b+offset,sizeof(value));return value;}
bool pointer(Address p){return !(p&7)&&ReadOnly::range(p,8);}
struct Failure {Status status;};
void require(bool valid,Status error){if(!valid)throw Failure{error};}
struct Reads {
    const ReadOnly::Reader& source;Snapshot& out;
    void bytes(Address at,void* buffer,std::size_t n){
        require(ReadOnly::range(at,n)&&n<=8192&&out.readCalls<768&&n<=131072-out.readBytes,Status::ReadFailed);
        ++out.readCalls;out.readBytes+=static_cast<std::uint32_t>(n);
        const auto result=source.read(at,buffer,n);out.error=result.error;
        if(result.error||result.bytes!=n){if(!out.error)out.error=299;throw Failure{Status::ReadFailed};}
    }
    template<class T> T get(Address at){T value{};bytes(at,&value,sizeof(value));return value;}
    template<std::size_t N> std::array<Bytes,N> block(Address at){std::array<Bytes,N> value{};bytes(at,value.data(),N);return value;}
    template<std::size_t N> void same(Address at,const std::array<Bytes,N>& before){require(block<N>(at)==before,Status::Changed);}
};
void imageForm(Reads& r,Address base,Address object,Address vt,std::uint32_t id,Bytes type,Status error){
    require(pointer(object),error);const auto h=r.block<0x28>(object);
    require(field<Address>(h.data(),0)==base+vt&&h[0x26]==type&&(!id||field<std::uint32_t>(h.data(),0x20)==id),error);
}
float scale(Reads& r,Address object){
    const auto owner=r.get<Address>(object+0x748);require(pointer(owner),Status::ScaleUnavailable);
    const auto cache=r.get<Address>(owner+0xC8);require(pointer(cache),Status::ScaleUnavailable);
    const auto h=r.block<0x34>(cache);const float value=field<float>(h.data(),8);
    require((field<std::uint32_t>(h.data(),0x30)&2)&&std::isfinite(value)&&value>=0&&value<=1000000,Status::ScaleUnavailable);
    r.same(cache,h);require(r.get<Address>(object+0x748)==owner&&r.get<Address>(owner+0xC8)==cache,Status::Changed);return value;
}
std::uint64_t hash32(std::uint32_t key){std::uint64_t h=0xCBF29CE484222325ULL;for(unsigned i=0;i<4;++i){h^=static_cast<Bytes>(key>>(i*8));h*=0x100000001B3ULL;}return h;}
Address lookup(Reads& r,Address table,std::uint32_t key,unsigned stride,unsigned slotsOffset,unsigned countOffset,unsigned nextOffset,bool indirect){
    require(pointer(table),Status::WeaponUnavailable);
    const Address slots=r.get<Address>(table+slotsOffset),count=r.get<Address>(table+countOffset);
    require(pointer(slots)&&count&&count<=(1u<<20)&&!(count&(count-1)),Status::WeaponUnavailable);
    Address index=hash32(key)&(count-1);std::array<Address,64> seen{};unsigned visited=0;
    for(;visited<seen.size();++visited){
        require(index<count&&std::find(seen.begin(),seen.begin()+visited,index)==seen.begin()+visited,Status::WeaponUnavailable);seen[visited]=index;
        const Address at=slots+index*stride;const std::uint32_t next=r.get<std::uint32_t>(at+nextOffset);
        require(next!=0xFFFFFFFF,Status::WeaponUnavailable);
        Address keyAt=at;if(indirect){keyAt=r.get<Address>(at);require(pointer(keyAt),Status::WeaponUnavailable);}
        if(r.get<std::uint32_t>(keyAt)==key){require(r.get<Address>(table+slotsOffset)==slots&&r.get<Address>(table+countOffset)==count&&r.get<std::uint32_t>(at+nextOffset)==next,Status::Changed);return at;}
        index=next;
    }throw Failure{Status::WeaponUnavailable};
}
struct Equipment {
    Address inventory=0,holder=0,item=0,weapon=0,instance=0,vectorAddress=0,record=0;
    std::array<Bytes,24> inventoryVector{},equippedVector{};
    std::array<Bytes,0x30> holderHeader{};
    std::array<Bytes,0x38> itemHeader{};
    std::array<Bytes,24> ranges{};
    std::array<Bytes,40> handleRecord{};
};
Equipment weapon(Reads& r,Address base,Address player,Snapshot& out){
    Equipment e{};e.inventory=r.get<Address>(player+0x80);imageForm(r,base,player,Rva::rf3d2bc2b77ef,0,0xB9,Status::WeaponUnavailable);
    require(pointer(e.inventory)&&r.get<Address>(e.inventory)==base+Rva::r54ecb8144bcb,Status::WeaponUnavailable);
    e.inventoryVector=r.block<24>(e.inventory+0x60);const Address items=field<Address>(e.inventoryVector.data(),0),end=field<Address>(e.inventoryVector.data(),8),cap=field<Address>(e.inventoryVector.data(),16);
    require(pointer(items)&&end>=items&&cap>=end&&(end-items)%0x38==0&&(end-items)/0x38<=16384,Status::WeaponUnavailable);
    e.equippedVector=r.block<24>(e.inventory+0x78);const Address begin=field<Address>(e.equippedVector.data(),0),finish=field<Address>(e.equippedVector.data(),8),limit=field<Address>(e.equippedVector.data(),16);
    require(pointer(begin)&&finish>=begin&&limit>=finish&&(finish-begin)%16==0&&(finish-begin)/16<=256,Status::WeaponUnavailable);
    unsigned found=0;
    for(Address at=begin;at<finish;at+=16){
        const Address p=r.get<Address>(at);require(pointer(p),Status::WeaponUnavailable);const auto h=r.block<0x30>(p);const Address vt=field<Address>(h.data(),0);
        if(vt==base+Rva::r9a3f0ec544e7)continue;
        require(vt==base+Rva::raf38012be5a9,Status::WeaponUnavailable);require(++found==1,Status::WeaponUnavailable);
        e.holder=p;e.holderHeader=h;e.vectorAddress=at;
    }
    require(found==1,Status::WeaponUnavailable);
    const auto handle=field<std::uint32_t>(e.holderHeader.data(),8);require(handle!=0xFFFFFFFF&&field<Address>(e.holderHeader.data(),0x10)==0,Status::WeaponUnavailable);
    const Address manager=r.get<Address>(base+Rva::r4a795a299fc9);require(pointer(manager),Status::WeaponUnavailable);
    const Address first=lookup(r,manager+0x160,handle,16,8,16,8,false);const auto ownerKey=r.get<std::uint32_t>(first+4);
    const Address second=lookup(r,manager+0x130,ownerKey,16,8,16,8,true);const Address ownerMap=r.get<Address>(second);require(pointer(ownerMap),Status::WeaponUnavailable);
    e.record=lookup(r,ownerMap+8,handle,40,0x20,0x28,0x20,false);e.handleRecord=r.block<40>(e.record);
    const auto actorHandle=field<std::uint32_t>(e.handleRecord.data(),8);require(actorHandle!=0,Status::WeaponUnavailable);
    const Address actorTable=r.get<Address>(base+Rva::rb9dd4769a59d);require(pointer(actorTable),Status::WeaponUnavailable);
    const auto actorEntry=r.block<16>(actorTable+(actorHandle&0x7FFFF)*16ULL);
    require((field<std::uint32_t>(actorEntry.data(),0)&0xFFF80000)==((actorHandle&0x7FF80000)|0x80000000)&&field<Address>(actorEntry.data(),8)==player+0x28,Status::WeaponUnavailable);
    const unsigned itemIndex=field<std::uint16_t>(e.handleRecord.data(),0x1A);require(itemIndex<(end-items)/0x38,Status::WeaponUnavailable);
    e.item=items+itemIndex*0x38ULL;e.itemHeader=r.block<0x38>(e.item);e.weapon=field<Address>(e.itemHeader.data(),0);e.instance=field<Address>(e.itemHeader.data(),8);
    imageForm(r,base,e.weapon,Rva::r75ee8299be6a,0,0x3B,Status::WeaponUnavailable);require(pointer(e.instance)&&r.get<Address>(e.instance)==base+Rva::rf80c05b079e7,Status::WeaponUnavailable);
    out.weaponId=r.get<std::uint32_t>(e.weapon+0x20);require(out.weaponId!=0,Status::WeaponUnavailable);out.instance=e.instance;out.item=e.item;
    e.ranges=r.block<24>(e.instance+0x108);out.min=field<float>(e.ranges.data(),0);out.max=field<float>(e.ranges.data(),4);out.outside=field<float>(e.ranges.data(),0x14);
    out.firingData=r.get<Address>(e.instance+0xC0);out.projectiles=1;
    if(out.firingData){require(ReadOnly::range(out.firingData,0x39),Status::WeaponUnavailable);out.projectiles=r.get<Bytes>(out.firingData+0x38);}
    require(r.get<Address>(base+Rva::r4a795a299fc9)==manager&&r.get<Address>(base+Rva::rb9dd4769a59d)==actorTable,Status::Changed);
    r.same(actorTable+(actorHandle&0x7FFFF)*16ULL,actorEntry);return e;
}
void stableWeapon(Reads& r,Address base,Address player,const Equipment& e,const Snapshot& out){
    r.same(e.inventory+0x60,e.inventoryVector);r.same(e.inventory+0x78,e.equippedVector);r.same(e.holder,e.holderHeader);r.same(e.item,e.itemHeader);r.same(e.record,e.handleRecord);r.same(e.instance+0x108,e.ranges);
    require(r.get<Address>(player+0x80)==e.inventory&&r.get<Address>(e.vectorAddress)==e.holder&&r.get<Address>(e.instance)==base+Rva::rf80c05b079e7&&r.get<Address>(e.instance+0xC0)==out.firingData&&r.get<Address>(e.weapon)==base+Rva::r75ee8299be6a&&r.get<std::uint32_t>(e.weapon+0x20)==out.weaponId,Status::Changed);
    if(out.firingData)require(r.get<Bytes>(out.firingData+0x38)==out.projectiles,Status::Changed);
}
bool conditions(Reads& r,Address base,Address pages,std::uint32_t projectiles,Snapshot& out){
    require(pointer(pages),Status::PerkUnavailable);const Address node=r.get<Address>(pages),second=r.get<Address>(pages+0x58);
    require(second==0,Status::PerkUnavailable);if(!node)return true;
    require(pointer(node),Status::PerkUnavailable);const auto b=r.block<0x38>(node);
    require(field<Address>(b.data(),0)==0&&b[0x30]==0x60&&b[0x31]==0&&field<std::uint16_t>(b.data(),0x18)==14&&field<float>(b.data(),8)==3.0f&&field<Address>(b.data(),0x28)==0,Status::PerkUnavailable);
    const Address av=field<Address>(b.data(),0x20);imageForm(r,base,av,Rva::r7c537a9648c5,0x398,0x78,Status::PerkUnavailable);
    r.same(node,b);require(r.get<Address>(pages)==node&&r.get<Address>(pages+0x58)==second,Status::Changed);out.projectileConditionPredicted=true;return projectiles>=3;
}
float perks(Reads& r,Address base,Address player,Snapshot& out){
    const Address desc=base+Rva::r6a0dbf562da1+141*32;const auto metadata=r.block<32>(desc);const Address name=field<Address>(metadata.data(),0);
    require(name>=base&&name<base+imageSize&&metadata[8]==2&&field<std::uint32_t>(metadata.data(),0x18)==0,Status::PerkUnavailable);
    const auto text=r.block<19>(name);require(std::memcmp(text.data(),"Mod Gun Range Mult",19)==0,Status::PerkUnavailable);
    const Address holder=r.get<Address>(player+0x748);require(pointer(holder),Status::PerkUnavailable);const Address owner=r.get<Address>(holder+8);require(pointer(owner),Status::PerkUnavailable);
    const Address table=r.get<Address>(owner+0x440);std::array<CombatMath::RangeEffect,64> effects{};std::array<Bytes,24> header{};std::array<Address,64> pointers{};Address list=0,slot=0;
    if(table){require(pointer(table),Status::PerkUnavailable);slot=table+141*24;header=r.block<24>(slot);list=field<Address>(header.data(),0);out.candidates=field<std::uint32_t>(header.data(),0x10);require(out.candidates<=effects.size(),Status::PerkUnavailable);if(out.candidates){require(pointer(list),Status::PerkUnavailable);r.bytes(list,pointers.data(),out.candidates*8);}}
    for(unsigned i=0;i<out.candidates;++i){
        const Address entry=pointers[i];require(pointer(entry),Status::PerkUnavailable);const auto h=r.block<0x30>(entry);
        require(field<Address>(h.data(),0)==base+Rva::r069f5a861d99&&h[0x10]==141&&h[0x12]==2&&h[0x13]==0&&h[0x11]>=1&&h[0x11]<=3,Status::PerkUnavailable);
        const Address data=field<Address>(h.data(),0x18);require(pointer(data),Status::PerkUnavailable);const auto d=r.block<0x28>(data);const float value=field<float>(d.data(),0x18);
        require(field<Address>(d.data(),0x20)==0&&std::isfinite(value),Status::PerkUnavailable);
        const bool matched=conditions(r,base,field<Address>(h.data(),0x20),out.projectiles,out);
        effects[i]={static_cast<CombatMath::EntryOperation>(h[0x11]),matched?CombatMath::Condition::Matched:CombatMath::Condition::Rejected,value};r.same(data,d);r.same(entry,h);
    }
    if(table){r.same(slot,header);if(out.candidates){std::array<Address,64> again{};r.bytes(list,again.data(),out.candidates*8);require(again==pointers,Status::Changed);}}
    require(r.get<Address>(player+0x748)==holder&&r.get<Address>(holder+8)==owner&&r.get<Address>(owner+0x440)==table,Status::Changed);r.same(desc,metadata);
    const auto value=CombatMath::foldEp141(effects.data(),out.candidates,true);require(static_cast<bool>(value),Status::PerkUnavailable);return value.value;
}
std::string fixedText(Reads& r,Address entry){
    std::array<Address,8> seen{};
    for(unsigned depth=0;depth<seen.size();++depth){
        require(pointer(entry)&&std::find(seen.begin(),seen.begin()+depth,entry)==seen.begin()+depth,Status::CurveUnavailable);seen[depth]=entry;
        const auto h=r.block<0x18>(entry);if(field<std::uint32_t>(h.data(),8)&0x4000){entry=field<Address>(h.data(),0x10);continue;}
        std::string text;
        for(unsigned offset=0;offset<256;offset+=16){const auto part=r.block<16>(entry+0x18+offset);for(Bytes c:part){if(!c)return text;require(c<128,Status::CurveUnavailable);text+=static_cast<char>(c);}}
        throw Failure{Status::CurveUnavailable};
    }throw Failure{Status::CurveUnavailable};
}
struct Curve {std::array<CombatMath::Segment,256> segments{};std::size_t count=0;float extent=0;bool repeat=false;};
Curve curve(Reads& r,Address base,Snapshot& out){
    const auto enabled=r.get<Bytes>(base+Rva::r5a85cf72974f);const Address name=r.get<Address>(base+Rva::rfc3e44ef15f8);require(enabled<=1&&name>=base&&name<base+imageSize,Status::CurveUnavailable);
    constexpr char setting[]="bUsePercentOfMinToMaxRangeMultCurve";std::array<char,sizeof(setting)> settingName{};r.bytes(name,settingName.data(),settingName.size());require(std::memcmp(settingName.data(),setting,sizeof(setting))==0,Status::CurveUnavailable);
    out.curveEnabled=enabled!=0;Curve result{};if(!enabled)return result;
    const auto d=r.block<64>(base+Rva::r3267abfc2f7c);require(field<Address>(d.data(),0)==base+Rva::rc64a31cb2c05&&fixedText(r,field<Address>(d.data(),0x28))=="CombatFormulaPercentOfMinToMaxRangeDMGMult_DO",Status::CurveUnavailable);
    const Address c=field<Address>(d.data(),0x30);imageForm(r,base,c,Rva::r16c5ffd073f9,MciRetailFormId::curveTableImage,0x29,Status::CurveUnavailable);const auto h=r.block<0x48>(c);require(h[0x40]==0,Status::CurveUnavailable);
    auto path=fixedText(r,field<Address>(h.data(),0x30));const auto prefix=fixedText(r,r.get<Address>(base+Rva::raeb1ef0b3875));require(!prefix.empty()&&path.size()>=prefix.size(),Status::CurveUnavailable);
    std::array<Bytes,256> translate{};r.bytes(base+Rva::r3f1f7c4d6cc2,translate.data(),translate.size());std::array<std::uint32_t,256> crc{};r.bytes(base+Rva::r7520d6a18de0,crc.data(),sizeof(crc));
    for(std::size_t i=0;i<prefix.size();++i)require(translate[static_cast<Bytes>(path[i])]==translate[static_cast<Bytes>(prefix[i])],Status::CurveUnavailable);
    std::replace(path.begin(),path.end(),'/','\\');const auto slash=path.find_last_of('\\'),dot=path.find_last_of('.');require(slash!=std::string::npos&&dot!=std::string::npos&&dot>slash&&path.size()-dot-1<=4,Status::CurveUnavailable);
    const auto hash=[&](const std::string& s){std::uint32_t v=0;for(Bytes b:s){require(translate[b]!=0,Status::CurveUnavailable);v=(v>>8)^crc[(v^translate[b])&255];}return v;};
    const std::uint32_t file=hash(path.substr(slash+1,dot-slash-1)),directory=hash(path.substr(0,slash));std::array<Bytes,12> key{};std::memcpy(key.data(),&file,4);std::memcpy(key.data()+8,&directory,4);
    for(std::size_t i=dot+1;i<path.size();++i){const auto ch=translate[static_cast<Bytes>(path[i])];require(ch!=0,Status::CurveUnavailable);key[4+i-dot-1]=ch;}
    const Address manager=r.get<Address>(base+Rva::rf4b86e30c29b);require(pointer(manager),Status::CurveUnavailable);const Address owner=r.get<Address>(manager+0x20);require(pointer(owner),Status::CurveUnavailable);
    const Address table=owner+0x140;const auto th=r.block<0x28>(table);const Address slots=field<Address>(th.data(),8),count=field<Address>(th.data(),16);require(pointer(slots)&&count&&count<=8192&&!(count&(count-1)),Status::CurveUnavailable);
    Address index=file&(count-1),entry=0,slotAddress=0;std::array<Address,64> seen{};std::array<Bytes,16> slot{};
    for(unsigned n=0;n<seen.size();++n){require(index<count&&std::find(seen.begin(),seen.begin()+n,index)==seen.begin()+n,Status::CurveUnavailable);seen[n]=index;slotAddress=slots+index*16;slot=r.block<16>(slotAddress);const auto next=field<std::uint32_t>(slot.data(),8);require(next!=0xFFFFFFFF,Status::CurveUnavailable);const Address candidate=field<Address>(slot.data(),0);require(pointer(candidate),Status::CurveUnavailable);if(r.block<12>(candidate)==key){entry=candidate;break;}index=next;}
    require(entry!=0,Status::CurveUnavailable);const auto ch=r.block<32>(entry+0x20);const Address begin=field<Address>(ch.data(),0),end=field<Address>(ch.data(),8),cap=field<Address>(ch.data(),16);
    result.extent=field<float>(ch.data(),24);result.repeat=ch[28]!=0;require(pointer(begin)&&end>begin&&cap>=end&&(end-begin)%16==0&&(end-begin)/16<=result.segments.size()&&std::isfinite(result.extent)&&result.extent>0&&ch[28]<=1,Status::CurveUnavailable);
    result.count=static_cast<std::size_t>((end-begin)/16);std::array<Bytes,4096> raw{};r.bytes(begin,raw.data(),result.count*16);
    for(std::size_t i=0;i<result.count;++i){const auto* b=raw.data()+i*16;result.segments[i]={field<float>(b,0),field<float>(b,4),field<float>(b,8),field<unsigned>(b,12)};}
    std::array<Bytes,4096> after{};r.bytes(begin,after.data(),result.count*16);require(raw==after,Status::Changed);r.same(entry+0x20,ch);r.same(slotAddress,slot);r.same(table,th);r.same(c,h);r.same(base+Rva::r3267abfc2f7c,d);
    require(r.get<Address>(base+Rva::rdfcbe2506f7b)==c&&r.get<Bytes>(base+Rva::r5a85cf72974f)==enabled&&r.get<Address>(base+Rva::rf4b86e30c29b)==manager&&r.get<Address>(manager+0x20)==owner,Status::Changed);return result;
}
}
Equipped equipped(const ReadOnly::Reader& source,Address base,Address player) noexcept {
    Equipped result{};Snapshot detail{};
    try {
        require(ReadOnly::range(base,imageSize),Status::ReadFailed);Reads r{source,detail};
        const auto e=weapon(r,base,player,detail);stableWeapon(r,base,player,e,detail);
        result={Status::Ready,e.weapon,e.instance,e.item,detail.weaponId};
    }catch(const Failure& f){result.status=f.status;}catch(...){result.status=Status::ReadFailed;}
    return result;
}
Snapshot sample(const ReadOnly::Reader& source,Address base,const Target& target) noexcept {
    Snapshot out{};out.status=Status::NoTarget;out.targetId=target.formId;
    if(!target.actor){out.status=target.object?Status::UnsupportedTarget:Status::NoTarget;return out;}
    try{
        require(ReadOnly::range(base,imageSize)&&pointer(target.player)&&pointer(target.object)&&target.formId!=0,Status::NoTarget);Reads r{source,out};
        imageForm(r,base,target.player,Rva::rf3d2bc2b77ef,0,0xB9,Status::NoTarget);
        const auto header=r.block<0x28>(target.object);require(field<std::uint32_t>(header.data(),0x20)==target.formId&&(header[0x26]==0x55||header[0x26]==0xB9)&&field<Address>(header.data(),0)>=base&&field<Address>(header.data(),0)<base+imageSize,Status::NoTarget);
        out.playerScale=scale(r,target.player);out.targetScale=scale(r,target.object);
        const auto d0=CombatMath::referenceDistance({target.playerPosition[0],target.playerPosition[1],target.playerPosition[2]},{target.position[0],target.position[1],target.position[2]});require(static_cast<bool>(d0),Status::NoTarget);
        const auto distance=CombatMath::scaledHitDistance(d0.value,out.playerScale,out.targetScale,true);require(static_cast<bool>(distance),Status::ScaleUnavailable);out.distance=distance.value;
        const auto e=weapon(r,base,target.player,out);out.multiplier=perks(r,base,target.player,out);
        const auto ranges=CombatMath::applyEp141({out.min,out.max},out.multiplier);require(static_cast<bool>(ranges),Status::WeaponUnavailable);out.effectiveMin=ranges.ranges.min;out.effectiveMax=ranges.ranges.max;
        const auto c=curve(r,base,out);const CombatMath::CurveView view{c.segments.data(),c.count,c.extent,c.repeat};
        const auto value=CombatMath::retention(ranges.ranges,out.distance,out.outside,out.curveEnabled?CombatMath::CurveUse::Enabled:CombatMath::CurveUse::Disabled,out.curveEnabled?&view:nullptr);
        require(static_cast<bool>(value)&&value.value>=0,Status::CurveUnavailable);stableWeapon(r,base,target.player,e,out);r.same(target.object,header);out.value=value.value;out.status=Status::Ready;
    }catch(const Failure& failure){out.status=failure.status;out.value=CombatMath::unknown;}catch(...){out.status=Status::ReadFailed;out.value=CombatMath::unknown;}
    return out;
}
const char* reason(Status s) noexcept {
    switch(s){case Status::Disabled:return "Disabled";case Status::NoTarget:return "No VATS Actor target";case Status::UnsupportedTarget:return "Actor target required";case Status::Ready:return "Stage 3 prediction";case Status::WeaponUnavailable:return "Equipped weapon unavailable";case Status::ScaleUnavailable:return "Scale cache unavailable";case Status::PerkUnavailable:return "Perk/condition unsupported";case Status::CurveUnavailable:return "Range/curve unavailable";case Status::ReadFailed:return "Read unavailable";case Status::Changed:return "Updating";case Status::Stopped:return "Stopped";}return "Unavailable";
}
}
