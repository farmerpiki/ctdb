#pragma once
#include <fcntl.h>
#include <unistd.h>
#ifndef CTDB_USE_MODULES
#include <array>
#include <cstdint>
#include <span>
#endif
#include <ctdb/storage_api.hpp>

namespace storage_fixture {
// Change the final int32 field and repair the checksum, so recovery must detect
// the logical violation rather than merely rejecting a damaged checksum.
inline bool overwrite_last_i32(char const* path,std::int32_t value,std::size_t trailing) {
    int const fd=::open(path,O_RDWR);
    if(fd<0)return false;
    bool const result=[&] {
        std::array<unsigned char,4096> bytes{};
        auto const count=::pread(fd,bytes.data(),bytes.size(),0);
        if(count<=0 || static_cast<std::size_t>(count)<trailing+4 || trailing<8)return false;
        auto const size=static_cast<std::size_t>(count);
        for(unsigned i=0;i<4;++i)bytes[size-trailing-4+i]=static_cast<std::uint32_t>(value)>>(i*8);
        std::uint64_t hash=ctdb::detail::disk::basis;
        for(auto byte:std::span(bytes).first(size-trailing))ctdb::detail::disk::hash_byte(hash,byte);
        for(unsigned i=0;i<8;++i)bytes[size-trailing+i]=hash>>(i*8);
        return ::pwrite(fd,bytes.data(),size,0)==count;
    }();
    return ::close(fd)==0 && result;
}
}
