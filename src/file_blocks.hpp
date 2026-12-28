#pragma once
#include "file_channel.hpp"
#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>

namespace aios::files {
// Only Linux anonymous memory owned by the authenticated desktop can cross
// this boundary. Fixed lengths block resize races. Uploads are fully sealed.
// No pathname, disk handle, socket, pipe, or application-owned file.
constexpr int fixed = F_SEAL_GROW|F_SEAL_SHRINK;
constexpr int frozen = fixed|F_SEAL_WRITE|F_SEAL_SEAL;
inline bool block_buffer(int fd,int64_t length,bool input){
    struct stat st{};
    int seals=fcntl(fd,F_GET_SEALS);
    return fd>=0&&length>0&&seals>=0&&(input?(seals&frozen)==frozen:seals==fixed)&&
        !fstat(fd,&st)&&S_ISREG(st.st_mode)&&st.st_uid==1000&&st.st_nlink==0&&st.st_size==length;
}
struct Upload {
    int fd=-1;
    explicit Upload(std::string_view bytes){
        if(bytes.empty()||bytes.size()>block_limit)return;
        int tmp=memfd_create("aios-block",MFD_ALLOW_SEALING|MFD_CLOEXEC);
        if(tmp<0)return;
        if(write(tmp,bytes.data(),bytes.size())==ssize_t(bytes.size())&&!fcntl(tmp,F_ADD_SEALS,frozen))
            fd=tmp;
        else close(tmp);
    }
    Upload(const Upload&)=delete;
    ~Upload(){if(fd>=0)close(fd);}
};
}
