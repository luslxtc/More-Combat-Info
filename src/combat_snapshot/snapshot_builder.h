#pragma once

#include "../distance/distance.h"
#include "../runtime/read_only_memory.h"
#include <cstddef>

namespace LabCombat {

class CountedReader final:public ReadOnly::Reader {
public:
    explicit CountedReader(const ReadOnly::Reader& source):source_(source){}
    ReadOnly::Result read(ReadOnly::Address at,void* out,std::size_t size) const noexcept override {
        ++calls;bytes+=static_cast<unsigned>(size);return source_.read(at,out,size);
    }
    mutable unsigned calls=0,bytes=0;
private:
    const ReadOnly::Reader& source_;
};

void collectAttackPasses(const ReadOnly::Reader&,ReadOnly::Address base,
                         Distance::Snapshot& snapshot,bool countReads,bool trace=false);
}
