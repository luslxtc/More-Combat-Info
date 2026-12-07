#pragma once
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>
#include <charconv>
#include <cstring>
#include <string>
#include <string_view>

namespace MoreCombatInfo::Configuration {
struct Options {std::string mode="Simple";std::wstring directory=L"diagnostics";bool diagnostics=false,enabled=true,onlyInVats=true;};

namespace detail {
inline char asciiLower(char c) noexcept {
    return (c>='A'&&c<='Z')?static_cast<char>(c-'A'+'a'):c;
}
inline bool iequals(std::string_view a,const char* b) noexcept {
    const std::size_t n=std::strlen(b);
    if(a.size()!=n)return false;
    for(std::size_t i=0;i<n;++i)
        if(asciiLower(a[i])!=asciiLower(b[i]))return false;
    return true;
}
inline std::string_view trim(std::string_view s) noexcept {
    while(!s.empty()&&(s.front()==' '||s.front()=='\t'||s.front()=='\r'))s.remove_prefix(1);
    while(!s.empty()&&(s.back()==' '||s.back()=='\t'||s.back()=='\r'))s.remove_suffix(1);
    return s;
}
inline std::string_view stripQuotes(std::string_view s) noexcept {
    if(s.size()>=2&&((s.front()=='"'&&s.back()=='"')||(s.front()=='\''&&s.back()=='\'')))
        return s.substr(1,s.size()-2);
    return s;
}
inline bool readIniBytes(const std::wstring& path,std::string& utf8Out) {
    utf8Out.clear();
    const HANDLE file=CreateFileW(path.c_str(),GENERIC_READ,
        FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,nullptr,
        OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr);
    if(file==INVALID_HANDLE_VALUE)return false;
    LARGE_INTEGER size{};
    if(!GetFileSizeEx(file,&size)||size.QuadPart<0||size.QuadPart>1024*1024){
        CloseHandle(file);return false;
    }
    std::string raw(static_cast<std::size_t>(size.QuadPart),'\0');
    DWORD readBytes=0;
    const BOOL ok=raw.empty()?TRUE:ReadFile(file,&raw[0],static_cast<DWORD>(raw.size()),&readBytes,nullptr);
    CloseHandle(file);
    if(!ok||readBytes!=raw.size())return false;
    if(raw.size()>=2&&static_cast<unsigned char>(raw[0])==0xFF&&static_cast<unsigned char>(raw[1])==0xFE){
        const int wlen=static_cast<int>((raw.size()-2)/sizeof(wchar_t));
        if(wlen<=0)return true;
        std::wstring wide(static_cast<std::size_t>(wlen),L'\0');
        std::memcpy(&wide[0],raw.data()+2,static_cast<std::size_t>(wlen)*sizeof(wchar_t));
        const int ulen=WideCharToMultiByte(CP_UTF8,0,wide.data(),wlen,nullptr,0,nullptr,nullptr);
        if(ulen>0){
            utf8Out.resize(static_cast<std::size_t>(ulen));
            WideCharToMultiByte(CP_UTF8,0,wide.data(),wlen,&utf8Out[0],ulen,nullptr,nullptr);
        }
        return true;
    }
    if(raw.size()>=3&&static_cast<unsigned char>(raw[0])==0xEF&&
       static_cast<unsigned char>(raw[1])==0xBB&&static_cast<unsigned char>(raw[2])==0xBF)
        utf8Out.assign(raw.data()+3,raw.size()-3);
    else
        utf8Out=std::move(raw);
    return true;
}
inline std::wstring decodeWide(std::string_view text) {
    if(text.empty())return {};
    int needed=MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,text.data(),static_cast<int>(text.size()),nullptr,0);
    UINT codePage=CP_UTF8;DWORD flags=MB_ERR_INVALID_CHARS;
    if(needed<=0){
        codePage=CP_ACP;flags=0;
        needed=MultiByteToWideChar(CP_ACP,0,text.data(),static_cast<int>(text.size()),nullptr,0);
        if(needed<=0)return {};
    }
    std::wstring out(static_cast<std::size_t>(needed),L'\0');
    MultiByteToWideChar(codePage,flags,text.data(),static_cast<int>(text.size()),&out[0],needed);
    return out;
}
inline long long parseInt(std::string_view text) noexcept {
    text=trim(text);
    if(text.size()>=2&&text.front()=='+'&&text[1]>='0'&&text[1]<='9')text.remove_prefix(1);
    long long value=0;
    const auto res=std::from_chars(text.data(),text.data()+text.size(),value);
    return res.ec==std::errc()?value:0;
}
template<typename Callback>
inline void forEachEntry(std::string_view content,Callback&& callback) {
    std::string_view section;
    std::size_t pos=0;
    while(pos<=content.size()){
        const auto nl=content.find('\n',pos);
        auto line=nl==std::string_view::npos?content.substr(pos):content.substr(pos,nl-pos);
        pos=nl==std::string_view::npos?content.size()+1:nl+1;
        line=trim(line);
        if(line.empty()||line.front()==';'||line.front()=='#')continue;
        if(line.front()=='['){
            const auto close=line.find(']');
            if(close!=std::string_view::npos)section=trim(line.substr(1,close-1));
            continue;
        }
        const auto eq=line.find('=');
        if(eq==std::string_view::npos||section.empty())continue;
        const auto key=trim(line.substr(0,eq));
        if(key.empty())continue;
        const auto val=stripQuotes(trim(line.substr(eq+1)));
        callback(section,key,val);
    }
}
inline void applyOptionEntry(Options& out,std::string_view section,std::string_view key,std::string_view val) {
    if(iequals(section,"Display")){
        if(iequals(key,"Mode")){
            out.mode.clear();
            for(unsigned char c:val){
                if(out.mode.size()>=63)break;
                out.mode.push_back(c<128?static_cast<char>(c):'?');
            }
            if(out.mode.empty())out.mode="Simple";
        }else if(iequals(key,"OnlyInVats")){
            out.onlyInVats=parseInt(val)!=0;
        }
    }else if(iequals(section,"Diagnostics")){
        if(iequals(key,"Directory"))out.directory=decodeWide(val);
        else if(iequals(key,"Enabled"))out.diagnostics=parseInt(val)==1;
    }else if(iequals(section,"Product")){
        if(iequals(key,"Enabled"))out.enabled=parseInt(val)==1;
    }
}
}

inline Options load(const std::wstring& ini) {
    Options out;
    std::string content;
    if(!detail::readIniBytes(ini,content))return out;
    detail::forEachEntry(content,[&](std::string_view section,std::string_view key,std::string_view val){
        detail::applyOptionEntry(out,section,key,val);
    });
    return out;
}
}
