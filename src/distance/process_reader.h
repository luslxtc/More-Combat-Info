#pragma once
#include "distance.h"
#include <Windows.h>

namespace Distance {

class ProcessReader final : public ReadOnly::Reader {
public:
    ProcessReader()=default;
    ~ProcessReader();
    ProcessReader(const ProcessReader&)=delete;
    ProcessReader& operator=(const ProcessReader&)=delete;
    bool connect(DWORD pid) noexcept;
    void close() noexcept;
    bool alive() const noexcept;
    ReadOnly::Result read(Address,void*,std::size_t) const noexcept override;
    Address base() const noexcept {return base_;}
    DWORD error() const noexcept {return error_;}
private:
    Address base_=0;
    DWORD error_=0;
};
}
