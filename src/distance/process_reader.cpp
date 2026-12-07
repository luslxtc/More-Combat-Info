#define NOMINMAX
#include "process_reader.h"
#include "../generated/runtime_rvas.generated.h"
#include "image_identity.h"
#include <cstring>
#include <string>

namespace {

ReadOnly::Result copySelf(ReadOnly::Address at,void* buffer,std::size_t bytes) noexcept {
    if(!ReadOnly::range(at,bytes)||bytes>65536)return {0,ERROR_INVALID_ADDRESS};
    SIZE_T copied=0;
    __try{
        std::memcpy(buffer,reinterpret_cast<const void*>(at),bytes);
        copied=bytes;
    }__except((GetExceptionCode()==EXCEPTION_ACCESS_VIOLATION||
               GetExceptionCode()==EXCEPTION_IN_PAGE_ERROR)?EXCEPTION_EXECUTE_HANDLER:EXCEPTION_CONTINUE_SEARCH){
        copied=0;
    }
    return {copied,copied==bytes?0u:ERROR_INVALID_ADDRESS};
}
}
namespace Distance {
ProcessReader::~ProcessReader(){close();}
void ProcessReader::close() noexcept {base_=0;}
bool ProcessReader::alive() const noexcept {return base_!=0;}
bool ProcessReader::connect(DWORD pid) noexcept {
    close();error_=0;
    try{
        if(pid!=GetCurrentProcessId()){error_=ERROR_ACCESS_DENIED;return false;}
        std::wstring path;
        for(DWORD cap=MAX_PATH;cap<=32768;cap*=2){
            path.assign(cap,L'\0');
            const DWORD chars=GetModuleFileNameW(nullptr,&path[0],cap);
            if(!chars){error_=GetLastError();if(!error_)error_=ERROR_BAD_PATHNAME;return false;}
            if(chars<cap){path.resize(chars);break;}
            if(cap==32768){error_=ERROR_BAD_PATHNAME;return false;}
        }
        if(!verifySteamDiskImage(path.c_str())){error_=ERROR_REVISION_MISMATCH;return false;}
        const HMODULE module=GetModuleHandleW(nullptr);
        if(!module){error_=ERROR_MOD_NOT_FOUND;return false;}
        const auto base=reinterpret_cast<Address>(module);

        IMAGE_DOS_HEADER dos{};
        auto header=copySelf(base,&dos,sizeof(dos));
        if(header.error||header.bytes!=sizeof(dos)||dos.e_magic!=IMAGE_DOS_SIGNATURE||dos.e_lfanew<=0){
            error_=ERROR_REVISION_MISMATCH;return false;
        }
        IMAGE_NT_HEADERS64 nt{};
        header=copySelf(base+static_cast<Address>(dos.e_lfanew),&nt,sizeof(nt));
        if(header.error||header.bytes!=sizeof(nt)||nt.Signature!=IMAGE_NT_SIGNATURE||
           nt.OptionalHeader.Magic!=IMAGE_NT_OPTIONAL_HDR64_MAGIC||nt.OptionalHeader.SizeOfImage!=imageSize){
            error_=ERROR_REVISION_MISMATCH;return false;
        }
        base_=base;

        constexpr unsigned char marker[]={0xF3,0x0F,0x10,0x81,0x38,0x01,0x00,0x00,0xB0,0x01,0xF3,0x0F,0x11,0x42,0x08,0xC7,0x02,0x00,0x00,0x00,0x00,0xC3};
        unsigned char actual[sizeof(marker)]{};const auto r=read(base_+Rva::rbef6acd9e65b,actual,sizeof(actual));
        if(r.error||r.bytes!=sizeof(actual)||std::memcmp(actual,marker,sizeof(marker))){error_=ERROR_REVISION_MISMATCH;close();return false;}
        return true;
    }catch(...){error_=ERROR_NOT_ENOUGH_MEMORY;close();return false;}
}
ReadOnly::Result ProcessReader::read(Address at,void* buffer,std::size_t bytes) const noexcept {
    if(!base_)return {0,ERROR_INVALID_ADDRESS};
    return copySelf(at,buffer,bytes);
}
}
