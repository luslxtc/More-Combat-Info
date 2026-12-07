#define NOMINMAX
#include "image_identity.h"
#include "../generated/mci_steam_172811.generated.h"
#include <Windows.h>
#include <bcrypt.h>
#include <cstring>
#include <vector>

namespace Distance {
namespace {

struct FileHandle {
    HANDLE value=INVALID_HANDLE_VALUE;
    ~FileHandle(){if(value!=INVALID_HANDLE_VALUE)CloseHandle(value);}
};
struct AlgorithmHandle {
    BCRYPT_ALG_HANDLE value=nullptr;
    ~AlgorithmHandle(){if(value)BCryptCloseAlgorithmProvider(value,0);}
};
struct HashHandle {
    BCRYPT_HASH_HANDLE value=nullptr;
    ~HashHandle(){if(value)BCryptDestroyHash(value);}
};
}
bool verifySteamDiskImage(const wchar_t* path) noexcept {
    constexpr int revision=MciRetailRva::gameRevision;
    constexpr auto& expected=MciRetailRva::sha256Bytes;
    if(!path)return false;
    try{
        DWORD ignored=0;const auto size=GetFileVersionInfoSizeW(path,&ignored);
        if(!size||size>1024*1024)return false;
        std::vector<unsigned char> version(size);
        if(!GetFileVersionInfoW(path,0,size,version.data()))return false;
        VS_FIXEDFILEINFO* info=nullptr;UINT bytes=0;
        if(!VerQueryValueW(version.data(),L"\\",reinterpret_cast<void**>(&info),&bytes)||bytes<sizeof(*info)||
           info->dwFileVersionMS!=MAKELONG(7,1)||info->dwFileVersionLS!=MAKELONG(11,revision))return false;
        FileHandle file{CreateFileW(path,GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,
            nullptr,OPEN_EXISTING,FILE_FLAG_SEQUENTIAL_SCAN,nullptr)};
        if(file.value==INVALID_HANDLE_VALUE)return false;
        AlgorithmHandle algorithm;
        if(BCryptOpenAlgorithmProvider(&algorithm.value,BCRYPT_SHA256_ALGORITHM,nullptr,0)<0)return false;
        DWORD n=0,returned=0;
        if(BCryptGetProperty(algorithm.value,BCRYPT_OBJECT_LENGTH,reinterpret_cast<PUCHAR>(&n),sizeof(n),
            &returned,0)<0||n>1024*1024)return false;
        std::vector<unsigned char> object(n),buffer(64*1024);
        HashHandle hash;
        if(BCryptCreateHash(algorithm.value,&hash.value,object.data(),n,nullptr,0,0)<0)return false;
        DWORD count=0;bool good=true;
        for(;;){
            if(!ReadFile(file.value,buffer.data(),static_cast<DWORD>(buffer.size()),&count,nullptr)){good=false;break;}
            if(!count)break;
            if(BCryptHashData(hash.value,buffer.data(),count,0)<0){good=false;break;}
        }
        unsigned char actual[32]{};
        return good&&BCryptFinishHash(hash.value,actual,sizeof(actual),0)>=0&&
            std::memcmp(actual,expected,sizeof(actual))==0;
    }catch(...){return false;}
}
}
